#include <asdl/rewrite.hpp>

#include <iostream>
#include <stdexcept>
#include <string_view>

namespace r = asdl::rewrite;
namespace {
std::size_t checks = 0;
void check(bool result, const char* message) {
    ++checks;
    if (!result) throw std::runtime_error(message);
}
template <typename F> void rejects(F&& f, std::string_view message) {
    ++checks;
    try {
        f();
    } catch (const std::exception& e) {
        if (std::string_view(e.what()).find(message) != std::string_view::npos)
            return;
        throw std::runtime_error("wrong rejection: " + std::string(e.what()));
    }
    throw std::runtime_error("expected rejection");
}
constexpr std::string_view typed = R"((node expr Add integer
    (field left (node expr Number integer (field value (int 42))))
    (field right (node expr Number integer (field value (int 0))))))";
constexpr std::string_view eliminate = R"((datalog
    (rule (replace ?a ?left)
        (ast ?a expr Add integer)
        (field ?a left ?left)
        (field ?a right ?right)
        (ast ?right expr Number integer)
        (field ?right value ?v)
        (integer ?v 0))))";
}

int main() {
    const auto root = r::parse(typed);
    const auto expected = r::parse("(node expr Number integer (field value (int 42)))");
    check(r::datalog(root, eliminate) == expected, "typed AST identity elimination");
    check(root == r::parse(typed), "input unchanged");
    check(r::datalog(root, "(datalog)") == root, "empty program is identity");
    check(r::datalog(root, R"((datalog
        (rule (replace ?a ?left)
            (ast ?a expr Add integer)
            (field ?a left ?left)
            (field ?a right ?right)
            (field ?right value ?v)
            (integer ?v ?n)
            (@smt (= x0 0) ?n))))") == expected, "real SMT guard");

    check(r::datalog(root, R"((datalog
        (rule (replace ?a ?left)
            (ast ?a expr Add integer)
            (field ?a left ?left)
            (field ?a right ?right)
            (field ?right value ?v)
            (integer ?v ?n)
            (@exists (= w x0) -1 1 ?n))))") == expected, "real bounded SMT witness");

    // Recursive Datalog transitive closure over child facts.
    const auto generic = r::parse("(wrap (mid (target a)))");
    const auto target = r::parse("(target a)");
    check(r::datalog(generic, R"((datalog
        (decl descendant integer integer)
        (rule (descendant ?p ?c) (child ?p _ ?c))
        (rule (descendant ?p ?c) (child ?p _ ?i) (descendant ?i ?c))
        (rule (replace ?r ?t) (root ?r) (descendant ?r ?t) (head ?t target))))")
        == target, "recursive Datalog rewrite");

    check(r::datalog(generic, R"((datalog
        (input keep symbol)
        (fact (keep mid))
        (decl permitted integer)
        (rule (permitted ?n) (head ?n ?h) (not (keep ?h)))
        (rule (replace ?r ?t) (root ?r) (head ?t target) (permitted ?t))))")
        == target, "typed base facts and stratified negation");

    const auto args = r::parse("(pair a b)");
    check(r::datalog(args, "(datalog (rule (replace 2 3)))") == r::parse("(pair b b)"),
          "preorder IDs including list heads");
    check(r::datalog(args, "(datalog (rule (replace 0 0)))") == args,
          "identity replacement");
    check(r::datalog(r::parse("(pair 42 ?x)"),
        "(datalog (rule (replace ?r ?n) (root ?r) (atom ?n (symbol 42))))")
        == r::parse("42"), "explicit numeric-looking symbol");
    check(r::datalog(r::parse("(pair 42 ?x)"),
        "(datalog (rule (replace ?r ?n) (root ?r) (atom ?n (symbol ?x))))")
        == r::parse("?x"), "explicit variable-looking symbol");
    check(r::datalog(args, "(datalog (rule (replace 0 2)) (rule (replace 2 3)))")
        == r::parse("b"), "transitive application against snapshot");

    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 0 2)) (rule (replace 0 3)))"); }, "conflicting");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 2 3)) (rule (replace 3 2)))"); }, "cyclic");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 2 0)))"); }, "cyclic");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 0 1)) (rule (replace 2 3)) (rule (replace 3 2)))"); },
        "cyclic"); // unreachable after root replacement still invalid
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 0 -1)))"); }, "unknown term id");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 99 0)))"); }, "unknown term id");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace ?a ?b) (root ?a)))"); }, "unbound");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace ?a ?b) (atom ?a ?b)))"); }, "type mismatch");
    rejects([&] { (void)r::datalog(args,
        "(datalog (decl d integer) (rule (d 0) (not (d 0))))"); }, "recursion through negation");
    rejects([&] { (void)r::datalog(args,
        "(datalog (fact (atom 3 forged)))"); }, "explicitly declared input");
    rejects([&] { (void)r::datalog(args,
        "(datalog (decl replace integer integer))"); }, "duplicate");
    rejects([&] { (void)r::datalog(args,
        "(datalog (rule (replace 9223372036854775808 0)))"); }, "signed 64-bit");
    r::Limits tiny; tiny.steps = 1;
    rejects([&] { (void)r::datalog(args, "(datalog)", tiny); }, "budget");
    r::Limits one_round; one_round.rounds = 1;
    rejects([&] { (void)r::datalog(args, "(datalog (rule (replace 0 2)))", one_round); },
        "round budget");
    const auto duplicating = r::parse("(pair (large a b c d e f g h i j) x x x x x x x x x x)");
    r::Limits bounded; bounded.nodes = 60;
    rejects([&] { (void)r::datalog(duplicating, R"((datalog
        (rule (replace ?x ?large) (atom ?x x) (head ?large large))))", bounded); },
        "output node budget");
    check(args == r::parse("(pair a b)"), "all rejected transforms leave source unchanged");
    std::cout << checks << " Datalog provider checks passed\n";
}
