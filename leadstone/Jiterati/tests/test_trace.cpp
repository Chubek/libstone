#include "Jiterati-JIT.hpp"
#include "Jiterati-Trace.hpp"

#include "PassInterpreter.hpp"

using namespace jiterati::trace;

namespace {

class Countdown final : public Machine {
public:
    explicit Countdown(std::uint64_t increment) : increment_(increment) {}

    std::vector<std::uint64_t> initialize(std::vector<std::uint64_t> const& args) const override {
        return {0, args.at(0)};
    }

    Control step(std::size_t, Context& c) const override {
        auto remaining = c.load(1);
        c.store(0, c.binary(BinaryOp::Add, c.load(0), c.constant(increment_)));
        if (!c.test(remaining)) return {0, true};
        c.store(1, c.binary(BinaryOp::Sub, remaining, c.constant(1)));
        return {0};
    }

private:
    std::uint64_t increment_;
};

} // namespace

int main() {
    SDK sdk;
    Options options;
    options.hot_threshold = 2;
    sdk.register_semantics("countdown", [](SExpr const& expr) {
        CHECK(expr.is_list && expr.items.size() == 2 && expr.items[0].atom == "increment");
        return std::make_unique<Countdown>(std::stoull(expr.items[1].atom));
    });

    Session custom(sdk.load("countdown", "(increment 3) ; inline comment"), options);
    CHECK(custom.run({9}) == 30);
    CHECK(custom.stats().recorded == 1 && custom.stats().trace_hits == 7 && custom.stats().side_exits == 1);
    CHECK(custom.run({0}) == 3);  // A guard bails after a speculative store.
    CHECK(custom.stats().side_exits == 2);

#if defined(__x86_64__) || defined(_M_X64)
    auto amd64 = jiterati::jit::make_backend("amd64");
    auto assembly = custom.emit_assembly(0, *amd64);
    CHECK(assembly.find("trace_0:") != std::string::npos);
    CHECK(assembly.find("ret") != std::string::npos);
    Session native(sdk.load("countdown", "(increment 3)"), options, std::move(amd64));
    CHECK(native.run({9}) == 30);
    CHECK(native.run({0}) == 3);
    CHECK(native.native_diagnostic(0).empty());
    CHECK(native.stats().native_traces == 1 && native.stats().native_hits == 7);
    CHECK(native.stats().side_exits == 2);
#endif

    auto cesk = R"(
        (program (n)
          (let x 1
            (letrec sum (lambda (k) (if (= k 0) x (+ k (sum (- k 1)))))
              (begin (set! x 2) (sum n)))))
    )";
    Session evaluator(sdk.load("cesk", cesk), options);
    CHECK(evaluator.run({6}) == 23);
    CHECK(evaluator.run({10}) == 57);
    CHECK(evaluator.run({0}) == 2);
    CHECK(evaluator.stats().recorded > 0 && evaluator.stats().trace_hits > 0);
    CHECK(evaluator.stats().side_exits > 0);
    Options interpret;
    interpret.hot_threshold = 0;
    Session cold(sdk.load("cesk", cesk), interpret);
    for (std::uint64_t n = 0; n < 20; ++n) CHECK(cold.run({n}) == evaluator.run({n}));

    auto graph = R"(
        (gmachine
          (params 1)
          (global bad 0)
          (global first 2 (push 0) (return))
          (global inc 1 (push 0) (eval) (push-int 1) (+) (return))
          (main
            (push-global bad)
            (push-arg 0) (push-global inc) (mkap)
            (push-global first) (mkap) (mkap) (eval) (halt)))
    )";
    Session reducer(sdk.load("gmachine", graph), options);
    CHECK(reducer.run({41}) == 42);
    CHECK(reducer.run({UINT64_MAX}) == 0);
    CHECK(reducer.run({98}) == 99);
    CHECK(reducer.stats().recorded > 0 && reducer.stats().trace_hits > 0);

#if defined(__x86_64__) || defined(_M_X64)
    Options machine_native = options;
    machine_native.max_trace_steps = 8;
    Session native_cesk(sdk.load("cesk", cesk), machine_native, jiterati::jit::make_backend("amd64"));
    CHECK(native_cesk.run({6}) == 23);
    CHECK(native_cesk.run({10}) == 57);
    CHECK(native_cesk.stats().native_hits > 0 && native_cesk.stats().side_exits > 0);

    Session native_graph(sdk.load("gmachine", graph), machine_native, jiterati::jit::make_backend("amd64"));
    CHECK(native_graph.run({41}) == 42);
    CHECK(native_graph.run({UINT64_MAX}) == 0);
    CHECK(native_graph.run({98}) == 99);
    CHECK(native_graph.stats().native_hits > 0);
#endif

    bool rejected = false;
    try { parse("(missing"); } catch (std::invalid_argument const&) { rejected = true; }
    CHECK(rejected);
    rejected = false;
    try { sdk.load("cesk", "(+ unbound 1)"); } catch (std::invalid_argument const&) { rejected = true; }
    CHECK(rejected);
    rejected = false;
    try { sdk.load("gmachine", "(gmachine (main (jump absent)))"); }
    catch (std::invalid_argument const&) { rejected = true; }
    CHECK(rejected);

    Options budget;
    budget.max_steps = 4;
    Session bounded(sdk.load("countdown", "(increment 1)"), budget);
    CHECK(bounded.run({3}) == 4);
    rejected = false;
    try { bounded.run({4}); } catch (std::runtime_error const&) { rejected = true; }
    CHECK(rejected);
}
