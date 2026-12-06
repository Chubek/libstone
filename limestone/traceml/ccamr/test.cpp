#include "ltrace.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>

namespace {
namespace frontend = limestone::traceml::ccamr_frontend;
namespace cesk = limestone::traceml::cesk_theta;
namespace ltrace = limestone::traceml::ltrace;
namespace ir = limestone::traceml::trace_ir;

void check(bool good, std::string_view message) {
  if (!good) throw std::runtime_error(std::string(message));
}

template<class T>
const T& get(const limestone::Result<T>& result) {
  if (!result) throw std::runtime_error(result.error().message);
  return result.value();
}

constexpr auto source_prefix = "{!Trace#f}\n{!TraceRed#f:(x)}\n";
auto scalar(std::string body) {
  return frontend::lower(std::string(source_prefix) + "function f(x) " + body + " end", "f", {});
}

void test(const std::string& source) {
  const auto lowered = frontend::lower(source, "dispatch", {{"program", 2}, {"bias", 0}});
  const auto& module = get(lowered);
  check(module.merge_points.size() == 1 && module.explicit_guards.size() == 1,
        "annotations must survive lowering");
  const auto analysis = ltrace::analyze(module.tape);
  check(get(analysis).backward_edges == 1 && get(analysis).stores >= 2,
        "expected real scalar tape instructions");
  const auto listing = frontend::print(module);
  check(listing.find("program green 2") != std::string::npos &&
        listing.find("bias blue 0") != std::string::npos, "stage information missing from dump");

  const frontend::Bindings inputs{{"acc", 0}, {"remaining", 8}};
  cesk::ExecutionOptions base, hot;
  base.hot_threshold = 0;
  hot.hot_threshold = 1;
  std::optional<cesk::MachineState> replay, before_exit;
  base.step_observer = [&](const cesk::StepObservation& o) {
    if (!replay && o.successor == module.merge_points.front()) replay = *o.state;
    if (o.successor == module.explicit_guards.front() && !o.state->flag) before_exit = *o.state;
  };

  const auto baseline = frontend::execute(module, inputs, base);
  const auto traced = frontend::execute(module, inputs, hot);
  const auto& r = get(traced);
  check(get(baseline).state == r.state && get(baseline).steps == r.steps &&
        r.state.stack == std::vector<cesk::Cell>{42}, "tracing changed scalar semantics");
  check(r.completed_trace_iterations > 0 && r.traces.size() == 1, "marked OSR never entered trace");
  check(std::any_of(r.side_exits.begin(), r.side_exits.end(), [&](const cesk::SideExit& exit) {
    return exit.resume_pc == module.explicit_guards.front() && exit.actual == 0 &&
           exit.guard.expected == 1;
  }), "guard did not side-exit at its source instruction");

  const auto structured = ltrace::structured(module, r.traces.front(), 1);
  const auto optimized = ltrace::rewrite(get(structured));
  ir::Trace foldable;
  foldable.next_vreg = 4;
  const auto inst = [](ir::Op op, uint32_t dst, std::vector<uint32_t> inputs = {}, int64_t imm = 0) {
    ir::Inst i;
    i.op = op;
    i.dst = dst;
    i.inputs = std::move(inputs);
    i.imm = imm;
    return i;
  };
  foldable.code = {inst(ir::Op::ConstInt, 1, {}, 40), inst(ir::Op::ConstInt, 2, {}, 2),
                   inst(ir::Op::Add, 3, {1, 2}), inst(ir::Op::Return, 0, {3})};
  const auto folded = ltrace::rewrite(foldable);
  cesk::MachineState scratch;
  check(get(folded).report.constants_folded == 1 &&
        get(ir::run(get(folded).trace, scratch)).result == 42, "expected real trace rewrite");
  check(replay && before_exit, "missing reference states");
  auto lhs = *replay, rhs = *replay;
  const auto ir_a = ir::run(get(structured), lhs);
  const auto ir_b = ir::run(get(optimized).trace, rhs);
  check(get(ir_a).kind == ir::RunKind::Completed && get(ir_b).kind == ir::RunKind::Completed &&
        lhs == rhs && lhs.pc == module.merge_points.front(), "rewrite changed recorded iteration");

  // Construct the state at the last loop header and replay the recorded
  // taken path on it. The failed guard must leave the exact baseline state,
  // with the final Double not yet performed.
  std::optional<cesk::MachineState> final_header;
  auto final_input = inputs;
  final_input["remaining"] = 1;
  final_input["acc"] = 21;
  base.step_observer = [&](const cesk::StepObservation& o) {
    if (!final_header && o.successor == module.merge_points.front()) final_header = *o.state;
  };
  check(get(frontend::execute(module, final_input, base)).state.stack.back() == 42,
        "bad final interpreter dispatch");
  check(final_header.has_value(), "no final merge state");
  auto deopt = *final_header;
  const auto side = ir::run(get(optimized).trace, deopt);
  check(get(side).kind == ir::RunKind::GuardExit && deopt == *before_exit &&
        deopt.pc == module.explicit_guards.front(), "trace failed to reconstruct deopt state");

  auto suspended = hot;
  suspended.suspend_after_steps = 17;
  const auto part = frontend::execute(module, inputs, suspended);
  check(get(part).checkpoint != nullptr, "budget should create a checkpoint");
  const auto resumed = ltrace::resume(module, get(part), hot);
  check(get(resumed).state == r.state && get(part).steps + get(resumed).steps == r.steps,
        "checkpoint/resume changed semantics");

  hot.native_loops = true;
  const auto native = frontend::execute(module, inputs, hot);
  check(get(native).state == r.state && get(native).steps == r.steps,
        "optional native execution changed semantics");

  const auto another = frontend::lower(source, "dispatch", {{"program", 0}, {"bias", 0}});
  check(get(frontend::execute(get(another), {{"acc", 1}, {"remaining", 8}}, hot)).state.stack.back() == 256,
        "green key did not select another specialization");
  const auto restaged = frontend::lower(source, "dispatch", {{"program", 2}, {"bias", 3}});
  check(get(frontend::execute(get(restaged), inputs, hot)).state.stack.back() == 72,
        "blue stage evaluation did not change emitted code");
  check(get(frontend::execute(module, {{"acc", 1}, {"remaining", 2}}, hot)).state.stack.back() == 8,
        "red inputs were incorrectly specialized");

  const auto no_hint = scalar("while x > 0 do x = x - 1 end return x");
  check(get(frontend::execute(get(no_hint), {{"x", 20}}, hot)).traces.empty(),
        "unmarked loop should remain interpreted");
  auto masked = hot;
  masked.trace_header = [](size_t) { return false; };
  check(get(frontend::execute(module, inputs, masked)).traces.empty(), "host merge policy was ignored");

  const auto branches = scalar(
    "local y = 0 do local x = 2 y = x end while x > 0 do if y == 2 then break end x = x - 1 end "
    "if x == 0 then return y elseif x == 1 then return 7 else return x end");
  check(get(frontend::execute(get(branches), {{"x", 3}})).state.stack.back() == 3,
        "shadowing or break changed semantics");
  check(get(frontend::execute(get(branches), {{"x", 0}})).state.stack.back() == 2,
        "if arm or local scope is broken");
  const auto ops = scalar("ltrace.store(x, ltrace.op('Add', ltrace.load(x), 2)) return x");
  check(get(frontend::execute(get(ops), {{"x", 40}})).state.stack.back() == 42,
        "ltrace ISA/memory intrinsics must lower to real instructions");
  check(!scalar("return ltrace.op('Jump', x, x)"), "invalid raw ISA operation accepted");
  check(!scalar("local y <const> = x ltrace.store(y, 2) return y"), "writes to const accepted");
  const auto wraps = scalar("return x + 1");
  check(get(frontend::execute(get(wraps), {{"x", std::numeric_limits<cesk::Cell>::max()}})).state.stack.back()
        == std::numeric_limits<cesk::Cell>::min(), "Lua integer addition must wrap");
  const auto boolean = scalar("return not 0 or (x == 0 and true ~= 1)");
  check(get(boolean).returns_boolean &&
        get(frontend::execute(get(boolean), {{"x", 0}})).state.stack.back() == 1 &&
        get(frontend::execute(get(boolean), {{"x", 1}})).state.stack.back() == 0,
        "incorrect Lua boolean semantics");

  auto corrupt = module;
  corrupt.tape[corrupt.explicit_guards.front()] = {cesk::Opcode::Stop};
  check(!ltrace::validate(corrupt), "invalid guard map accepted");
  corrupt = module;
  corrupt.tape.front() = {cesk::Opcode::Drop};
  check(!ltrace::validate(corrupt), "invalid prologue accepted");
  auto bad_trace = get(structured);
  bad_trace.guards.front().code_index = bad_trace.code.size();
  check(!ltrace::rewrite(bad_trace), "rewriter accepted malformed deopt table");
  check(!frontend::execute(module, {{"remaining", 2}}), "arity validated too late");
  check(!frontend::lower(source, "dispatch", {{"program", 2}, {"bias", 0}, {"remaining", 3}}),
        "red argument cannot be supplied during specialization");
  check(!frontend::lower("function f() return 0 end", "f", {}), "unannotated source accepted");
  check(!scalar("return ltrace.stage(x)"), "red input escaped into specialization");
  check(!scalar("return x / 2"), "non-equivalent Lua division was accepted");
  check(!scalar("if x then return 1 end return 2"), "integer accepted as scalar condition");
  check(!scalar("ltrace.merge() return x"), "misplaced merge marker accepted");
  check(!scalar("return global"), "unexpected globals allowed");
  check(!scalar("while x > 0 do x = x - 1 end"), "missing return not detected");
}
} // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  try {
    std::ifstream source(argv[1]);
    check(static_cast<bool>(source), "cannot open fixture");
    test({std::istreambuf_iterator<char>(source), {}});
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
