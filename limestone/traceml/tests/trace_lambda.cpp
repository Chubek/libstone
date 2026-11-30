#include "../lang/lower.hpp"
#include "../traceml.hpp"

#include <cstdlib>
#include <iostream>

namespace trace = limestone::traceml;
namespace lang = trace::lang;
namespace tl = lang::tracelambda;
namespace cesk = trace::cesk_theta;
using limestone::Error;
using limestone::Result;

namespace {

void require(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(1);
  }
}

template<class T>
T take(Result<T> result) {
  if (!result) {
    std::cerr << result.error().message << '\n';
    std::exit(1);
  }
  return std::move(result.value());
}

lang::LoweredTape lower(std::string_view source) {
  return take(lang::lower_to_cesk(take(tl::compile(source))));
}

void result_is(std::string_view source, int64_t expected, bool compare_legacy = true) {
  const auto program = lower(source);
  const auto run = take(lang::execute(program));
  require(!run.suspended && run.state.stack == std::vector<cesk::Cell>{expected}, source);
  if (compare_legacy)
    require(take(trace::evaluate(take(trace::compile(source)))) == expected, source);
}

void execution() {
  result_is("42", 42);
  result_is("((lambda x (lambda y (sub x y))) 52 10)", 42);
  result_is("((lambda x ((lambda x (add x 2)) 40)) 100)", 42);
  result_is("((lambda add (add 40)) (lambda x (add x 2)))", 42);
  result_is("(lambda x x)\n(begin (lambda y y) (mul (sub 9 3) 7))", 42);
  result_is("((lambda x 42) (add 9223372036854775807 1))", 42);
  result_is("(if (eq (neg -2) 2) 42 (neg -9223372036854775808))", 42);
  result_is("(if (lt 4 3) (neg -9223372036854775808) 42)", 42);
  result_is("((lambda n (if n 42 0)) 5)", 42);
  result_is("((lambda n (add (if n 40 0) n)) 2)", 42);
  result_is("((if 1 (lambda a 42) (lambda strict a 0)) (neg -9223372036854775808))",
            42, false);
  result_is("((lambda strict f (f 40)) (lambda x (add x 2)))", 42, false);
  result_is("((lambda strict x (lambda y (add x y))) 40 2)", 42, false);
}

void traps_and_provenance() {
  const std::pair<std::string_view, std::string_view> cases[] = {
    {"((lambda strict x 42)\n  (add 9223372036854775807 1))", "2:3"},
    {"(sub -9223372036854775808 1)", "1:1"},
    {"(mul -9223372036854775808 -1)", "1:1"},
    {"(neg -9223372036854775808)", "1:1"},
    {"(add\n  (neg -9223372036854775808)\n  (sub -9223372036854775808 1))", "2:3"},
    {"(begin\n  (neg -9223372036854775808)\n  42)", "2:3"},
  };
  for (const auto& [source, position] : cases) {
    const auto result = lang::execute(lower(source));
    require(!result && result.error().code == Error::Code::InvalidArgument &&
            result.error().message.starts_with("TraceML " + std::string(position) + ": ") &&
            result.error().message.find("overflow") != std::string::npos, source);
  }

  constexpr std::string_view source = "; branch\n (if (lt 1 2) 42 0)";
  const auto module = take(tl::compile(source));
  const auto program = take(lang::lower_to_cesk(module));
  require(program.source_map().size() == program.tape().size(), "missing PC provenance");
  for (const auto& origin : program.source_map())
    require(origin.node < module.nodes.size() &&
            origin.location == module.nodes[origin.node].location,
            "PC source map differs from TraceLambda");

  bool observed = false;
  cesk::ExecutionOptions options;
  options.step_observer = [&](const cesk::StepObservation& step) {
    if (step.instruction.opcode != cesk::Opcode::Branch) return;
    const auto& origin = program.source_map()[step.pc];
    require(origin.location == tl::SourceLocation{10, 2, 2} &&
            module.nodes[origin.node].op == tl::Op::If &&
            step.guard && step.guard->kind == cesk::GuardKind::Branch && step.guard->expected == 1,
            "branch observation has the wrong provenance or outcome");
    observed = true;
  };
  take(lang::execute(program, options));
  require(observed, "no branch observation");
}

void forcing() {
  const auto count = [](std::string_view source) {
    const auto program = lower(source);
    size_t forced = 0;
    cesk::ExecutionOptions options;
    options.step_observer = [&](const cesk::StepObservation& step) {
      if (step.instruction.opcode == cesk::Opcode::CheckedMul) ++forced;
    };
    auto run = take(lang::execute(program, options));
    require(run.state.stack == std::vector<cesk::Cell>{42}, source);
    return forced;
  };
  require(count("((lambda x (add x x)) (mul 3 7))") == 2, "lazy binder memoized");
  require(count("((lambda strict x (add x x)) (mul 3 7))") == 1, "strict binder did not force once");
  require(count("((lambda x 42) (mul 3 7))") == 0, "unused lazy argument forced");
  require(count("((lambda strict x 42) (mul 3 7))") == 1, "unused strict argument skipped");
}

void verification() {
  for (const auto source : {"(if 1 2)", "(lambda strict 5 x)", "(add 1)",
                            "(1 2)", "(if (lambda x x) 1 2)", "(add 1 (lambda x x))",
                            "((lambda x x) missing)", "(lambda x (x x))", "add"}) {
    require(!tl::compile(source), source);
  }
  const auto unbound = tl::compile(" ; comment\n missing");
  require(!unbound && unbound.error().message.starts_with("TraceML 2:2: unbound"),
          "missing scope diagnostic");
  const auto first_class = tl::compile("((lambda f (f 1 2)) add)");
  require(!first_class && first_class.error().code == Error::Code::Unsupported,
          "first-class primitive did not report Unsupported");

  auto module = take(tl::compile("((lambda strict x (add x 2)) 40)"));
  const auto text = take(tl::print(module));
  require(text.find("lambda.strict") != std::string::npos &&
          text.find("add.checked") != std::string::npos &&
          text.find("@1:19") != std::string::npos, "incomplete TraceLambda print");

  auto broken = module;
  broken.nodes.front().lexical_index = 6;
  require(!tl::verify(broken) && !lang::lower_to_cesk(broken), "accepted invalid lexical index");
  broken = module;
  broken.nodes.back().operands[0] = broken.nodes.size() - 1;
  require(!tl::verify(broken), "accepted cyclic operand reference");
  broken = module;
  // Every derived type must only reference earlier entries.
  const auto derived = std::find_if(broken.types.begin() + 4, broken.types.end(),
                                    [](const tl::TypeNode& type) {
                                      return type.kind == tl::TypeKind::Function;
                                    });
  require(derived != broken.types.end(), "module has no function type");
  derived->result = static_cast<tl::TypeId>(derived - broken.types.begin());
  require(!tl::verify(broken), "accepted cyclic function type");

  broken = take(tl::compile("(lambda strict x (set! x 42))"));
  broken.nodes.back().evaluation = tl::Evaluation::ByName;
  require(!tl::verify(broken), "accepted assignment to a by-name IR binding");
  broken = take(tl::compile("(let f 1 f)"));
  broken.nodes.back().op = tl::Op::LetRec;
  require(!tl::verify(broken), "accepted non-lambda letrec initializer in IR");

  // A function-valued entry is legal: the typed result exposes the closure.
  const auto function_module = take(tl::compile("(lambda x x)"));
  const auto function = take(lang::lower_to_cesk(function_module));
  const auto closure = take(lang::execute_typed(function_module, function));
  require(lang::kind_of(*closure) == lang::ValueKind::Function,
          "function-valued main did not produce a closure");
}

} // namespace

int main() {
  execution();
  traps_and_provenance();
  forcing();
  verification();
}
