#include "../lang/lower.hpp"
#include <cstdlib>
#include <iostream>

namespace trace = limestone::traceml;
namespace lang = trace::lang;
namespace tl = lang::tracelambda;
namespace cesk = trace::cesk_theta;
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

lang::ValueRef run(std::string_view source) {
  auto module = take(tl::compile(source));
  auto program = take(lang::lower_to_cesk(module));
  return take(lang::execute_typed(module, program));
}

std::string shown(std::string_view source) { return lang::print(*run(source)); }

void expect(std::string_view source, std::string_view text) {
  const auto value = shown(source);
  require(value == text, std::string(source) + " produced " + value + ", expected " + std::string(text));
}

void booleans() {
  expect("(if #t 42 0)", "42");
  expect("(if #f 42 0)", "0");
  expect("(not #f)", "#t");
  expect("(not #t)", "#f");
  expect("(and #t #f)", "#f");
  expect("(or #f #t)", "#t");
  expect("(and #t #t)", "#t");
  expect("(lt 1 2)", "#t");
  expect("(ge 1 2)", "#f");
  // Integer truthiness stays available for the legacy subset.
  expect("(if 1 42 0)", "42");
}

void floats() {
  expect("(fadd 1.5 2.25)", "3.75");
  expect("(fsub 1.5 2.25)", "-0.75");
  expect("(fmul 1.5 2.0)", "3.0");
  expect("(fdiv 3.0 2.0)", "1.5");
  expect("(fneg 2.0)", "-2.0");
  expect("(flt 1.0 2.0)", "#t");
  expect("(feq 1.0 1.0)", "#t");
  expect("(fle 2.0 1.0)", "#f");
  expect("(fadd 1e2 1.0)", "101.0");
  expect("(fadd +.5 2e+0)", "2.5");
  require(!tl::compile("1e-"), "accepted an incomplete exponent");
  // Floats are boxed, so they stay distinct from integers.
  require(!tl::compile("(fadd 1 2)"), "accepted an integer float operand");
  require(!tl::compile("(add 1.0 2.0)"), "accepted a float integer operand");
}

void tuples() {
  expect("(tuple-get (tuple 1 2 3) 1)", "2");
  expect("(tuple-get (tuple 1.5 #t) 0)", "1.5");
  expect("(tuple-get (tuple 1.5 #t) 1)", "#t");
  expect("(tuple-get (tuple (tuple 7 8) 9) 0)", "(7 8)");
  expect("(tuple-get (tuple 7 8) 0)", "7");
  expect("(tuple 1.5 (tuple 7 #t))", "(1.5 (7 #t))");
  std::string wide_tuple = "(tuple-get (tuple";
  for (size_t i = 0; i < 65; ++i) wide_tuple += " 0";
  expect(wide_tuple + " 42) 65)", "42");
  require(!tl::compile("(tuple-get (tuple 1) 3)"), "accepted an out-of-range tuple index");
  require(!tl::compile("(tuple-get 1 0)"), "accepted a projection from a non-tuple");
}

void records() {
  constexpr std::string_view point = "(deftype Point (record (x int) (y int)))\n";
  expect(std::string(point) + "(record-get (record Point (x 3) (y 4)) y)", "4");
  expect(std::string(point) + "(record-get (record Point (y 4) (x 3)) x)", "3");
  expect(std::string(point) + "(record Point (x 3) (y 4))", "{Point x=3 y=4}");
  expect(std::string(point) +
           "(let n 1 (record Point (y (set! n (add n 1))) (x (set! n (mul n 10)))))",
         "{Point x=20 y=2}");
  expect("(deftype Mixed (record (x int) (y float))) (record Mixed (y 1.5) (x 2))",
         "{Mixed x=2 y=1.5}");
  expect(std::string(point) +
           "(record-get (tuple-get (tuple (record Point (x 3) (y 4))) 0) y)", "4");
  expect("(deftype Container (record (pt (tuple int)))) "
           "(tuple-get (record-get (record Container (pt (tuple 42))) pt) 0)",
         "42");
  require(!tl::compile(std::string(point) + "(record Point (x 3))"), "accepted a missing field");
  require(!tl::compile(std::string(point) + "(record Point (x 3) (z 4))"), "accepted an unknown field");
  require(!tl::compile(std::string(point) + "(record-get (record Point (x 3) (y 4)) z)"),
          "accepted an unknown projection");
  require(!tl::compile(std::string(point) + "(record-get 1 x)"), "accepted a projection from an integer");
}

void unions() {
  constexpr std::string_view option = "(deftype Option (union (some int) (none unit)))\n";
  expect(std::string(option) +
           "(match (variant Option some 42) (some v) v (none u) 0)", "42");
  expect(std::string(option) +
           "(match (variant Option none) (some v) v (none u) 7)", "7");
  expect(std::string(option) +
           "(match (variant Option some 42) (none u) 0 (some v) v)", "42");
  expect(std::string(option) +
           "(match (variant Option none) (none u) 7 (some v) v)", "7");
  expect("(deftype Only (union (item int))) (match (variant Only item 42) (item x) x)", "42");
  expect(std::string(option) +
           "(match (tuple-get (tuple (variant Option some 42)) 0) (none u) 0 (some v) v)",
         "42");
  expect(std::string(option) +
           "(deftype Outer (union (inner Option))) "
           "(match (variant Outer inner (variant Option some 42)) "
           "   (inner o) (match o (some v) v (none u) 0))",
         "42");
  expect("(deftype Number (union (value float))) (variant Number value 1.5)", "<Number:0 1.5>");
  expect(std::string(option) + "(variant Option some 42)", "<Option:0 42>");
  require(!tl::compile(std::string(option) +
                       "(match (variant Option some 1) (some v) v)"),
          "accepted a non-exhaustive match");
  require(!tl::compile(std::string(option) + "(variant Option some #t)"),
          "accepted a wrong variant payload");
  require(!tl::compile(std::string(option) + "(variant Option none 1)"),
          "accepted a payload for a unit tag");
  // A tag may be matched through a function parameter.
  expect(std::string(option) +
           "((lambda strict o (match o (some v) (add v 1) (none u) 0)) (variant Option some 41))",
         "42");
}

void bindings() {
  expect("(let x 40 (add x 2))", "42");
  expect("(let x 1 (begin (set! x 42) x))", "42");
  expect("(let x 1 (begin (set! x (add x 41)) x))", "42");
  // Recursive functions through letrec.
  expect("(letrec f (lambda n (if (lt n 1) 0 (add n (f (sub n 1))))) (f 6))", "21");
  expect("(letrec f (lambda n (if (lt n 1) 1 (mul n (f (sub n 1))))) (f 5))", "120");
  // Mutation is observable through a captured cell.
  expect("(let x 1 (begin ((lambda strict y (set! x 42)) 0) x))", "42");
  expect("((lambda strict x (begin (set! x (let y 2 (add x y))) x)) 40)", "42");
  expect("((lambda x (let x 40 (set! x (add x 2)))) 0)", "42");
  require(!tl::compile("((lambda x (begin (set! x 42) x)) 1)"),
          "accepted assignment to a lazy parameter");
  require(!tl::compile("(lambda x (lambda strict y (set! x y)))"),
          "accepted assignment to a captured lazy parameter");
  require(!tl::compile("(letrec x x x)"), "accepted a self-referential letrec initializer");
  require(!tl::compile("(let x 1 (set! y 2))"), "accepted an unbound assignment");
  require(!tl::compile("(set! x 2)"), "accepted a top-level assignment");
}

void integers() {
  expect("(mod 17 5)", "2");
  expect("(bit-and 12 10)", "8");
  expect("(bit-or 12 10)", "14");
  expect("(bit-xor 12 10)", "6");
  expect("(shl 1 5)", "32");
  expect("(shr 32 5)", "1");
  expect("(gt 3 2)", "#t");
  expect("(le 2 2)", "#t");
}

void verification() {
  require(!tl::compile("(add #t 1)"), "accepted a boolean integer operand");
  require(!tl::compile("(not 1)"), "accepted an integer not operand");
  require(!tl::compile("(if 1.5 1 2)"), "accepted a float condition");
  require(!tl::compile("(deftype A (record (x int)))\n(deftype A (record (y int)))"),
          "accepted a duplicate declaration");
  require(!tl::compile("(deftype A (record (x Missing)))"), "accepted an unknown field type");
  require(!tl::compile("(record Nope (x 1))"), "accepted an undeclared record");
  require(static_cast<bool>(tl::compile("(letrec f (lambda x (f x)) (f 1))")),
          "rejected a well-typed recursive function");

  // The printed IR names the extended operations and nominal types.
  auto module = take(tl::compile("(deftype Point (record (x int)))\n(record-get (record Point (x 1)) x)"));
  const auto text = take(tl::print(module));
  require(text.find("record Point") != std::string::npos &&
          text.find("record.get") != std::string::npos, "incomplete TraceLambda print");
  require(tl::type_name(module, module.nodes.back().type) == "int", "wrong projection type");
  module.nodes.back().index = 1;
  require(!tl::verify(module), "accepted a malformed record projection index");
}

void malformed_results() {
  const auto floats = take(tl::compile("1.5"));
  const auto float_run = take(lang::execute(take(lang::lower_to_cesk(floats))));
  auto broken = float_run;
  broken.state.heap[0].fields.clear();
  require(!lang::result_value(floats, broken), "accepted an empty float object");
  broken = float_run;
  broken.state.stack_tags.clear();
  require(!lang::result_value(floats, broken), "accepted an untagged heap reference");
  require(!lang::result_value(tl::Module{}, float_run), "accepted an empty result module");
  auto module = floats;
  module.forms.back() = module.nodes.size();
  require(!lang::result_value(module, float_run), "accepted an out-of-range entry form");

  const auto variant = take(tl::compile("(deftype U (union (a int))) (variant U a 42)"));
  const auto variant_run = take(lang::execute(take(lang::lower_to_cesk(variant))));
  for (const auto invalid_tag : {-1, 1}) {
    broken = variant_run;
    broken.state.heap[0].tag = invalid_tag;
    require(!lang::result_value(variant, broken), "accepted an out-of-range variant tag");
  }
  broken = variant_run;
  broken.state.heap[0].kind = cesk::MachineState::HeapObject::Kind::Tuple;
  require(!lang::result_value(variant, broken), "accepted a tuple in place of a variant");
  broken = variant_run;
  broken.state.heap[0].field_tags[0] = cesk::MachineState::ValueKind::Closure;
  require(!lang::result_value(variant, broken), "accepted a tagged handle in place of an integer");
  broken = variant_run;
  broken.state.heap[0].field_tags[1] = cesk::MachineState::ValueKind::Heap;
  require(!lang::result_value(variant, broken), "accepted an out-of-range field tag");

  const auto function = take(tl::compile("(lambda x x)"));
  broken = take(lang::execute(take(lang::lower_to_cesk(function))));
  broken.state.closures.clear();
  require(!lang::result_value(function, broken), "accepted an out-of-range closure reference");
}

} // namespace

int main() {
  booleans();
  floats();
  tuples();
  records();
  unions();
  bindings();
  integers();
  verification();
  malformed_results();
}
