#include "LibSynth.hpp"
#include <iostream>
#include <iterator>
#include <sstream>

using namespace libstone::firestone::synth;
using I = std::int64_t;

// Optional external-solver adapter harness. LibSynth's default solver is the
// in-tree Headstone SMTLIB2 Session; this driver remains for compatibility
// checks with externally supplied solvers.
static SmtModelAnswer wire(std::string_view query, std::span<const std::string> input_names) {
    std::cout << "QUERY";
    for (const auto& name : input_names) std::cout << ' ' << name;
    std::cout << '\n' << query << "END_QUERY\n" << std::flush;
    std::string line, status;
    if (!std::getline(std::cin,line)) throw std::runtime_error("solver harness disconnected");
    std::istringstream input(line);
    input >> status;
    if (status == "unknown") return {SmtStatus::Unknown};
    if (status == "unsat") return {SmtStatus::Unsat};
    if (status != "sat") throw std::runtime_error("invalid test harness reply");
    if (input_names.empty()) return {SmtStatus::Sat};
    Inputs values;
    for (std::size_t i = 0; i < input_names.size(); ++i) {
        char kind = 0;
        if (!(input >> kind)) throw std::runtime_error("missing test model");
        if (kind == 'i') {
            I x = 0;
            if (!(input >> x)) throw std::runtime_error("bad model integer");
            values.emplace_back(x);
        } else if (kind == 'b') {
            int b = -1;
            if (!(input >> b) || (b != 0 && b != 1)) throw std::runtime_error("bad model Boolean");
            values.emplace_back(b == 1);
        } else throw std::runtime_error("bad model kind");
    }
    return {SmtStatus::Sat,std::move(values)};
}

static int verify_and_learn() {
    // Standalone Boolean guard pilot: prune false and true with real witnesses.
    Grammar grammar({Sort::Bool,Sort::Bool});
    const auto root=grammar.add_hole("Guard",Sort::Bool);
    const auto lhs=grammar.add_hole("Left",Sort::Bool), rhs=grammar.add_hole("NotRhs",Sort::Bool);
    const auto raw=grammar.add_hole("Right",Sort::Bool);
    const auto a=Expr::input(0,Sort::Bool), b=Expr::input(1,Sort::Bool);
    const auto reference=Expr::apply(Op::And,{a,Expr::apply(Op::Not,{b})});
    grammar.add_leaf(root,Expr::literal(false)); grammar.add_leaf(root,Expr::literal(true));
    grammar.add_leaf(lhs,a); grammar.add_leaf(raw,b);
    grammar.add_rule(rhs,Op::Not,{raw}); grammar.add_rule(root,Op::And,{lhs,rhs});
    auto oracle=symbolic_reference_oracle(grammar.signature(),reference,wire);
    auto result=cegis(grammar,root,{},oracle,{4,1000,100});
    if (result.search.status!=SearchStatus::Found || !TermEqual{}(result.search.term,reference) ||
        result.oracle_calls!=3 || result.counterexamples.size()!=2) return 1;

    auto x = Expr::input(0,Sort::Int);
    auto max = Expr::literal(std::numeric_limits<I>::max());
    auto inc = Expr::apply(Op::Add,{x,Expr::literal(I{1})});
    Contract contract{{Sort::Int},Sort::Int,{},{}};
    auto refuted = verify_symbolic_refinement_with_witness(contract,inc,wire);
    if (refuted.status!=Verification::Counterexample || refuted.reason!=Violation::UndefinedResult ||
        refuted.witness!=Inputs{max->value()}) return 2;
    contract.requires_term=Expr::apply(Op::Lt,{x,max});
    if (verify_symbolic_refinement_with_witness(contract,inc,wire).status!=Verification::Valid) return 3;
    auto partial = symbolic_reference_oracle({Sort::Int},inc,wire);
    if (partial(inc).status!=Verification::Unknown) return 4;
    std::cout << "OK\n" << std::flush;
    return 0;
}

static int sygus_example(std::string_view scenario, std::string_view action) {
    if (scenario == "positive") {
        auto p = parse_natural_problem(
            "Given Int x.\nReturn Int.\nUse constants 1.\nAllow add.\nFor 2, expect 3.\nFor -3, expect -2.");
        if (action == "export") { std::cout << export_sygus(p.grammar,p.root,p.examples); return 0; }
        std::string reply((std::istreambuf_iterator<char>(std::cin)),{});
        auto result = import_sygus(p.grammar,p.root,p.examples,reply);
        if (result.status!=SearchStatus::Found || result.term->op()!=Op::Add) return 5;
        return 0;
    }
    const auto one = Expr::literal(I{1}), top = Expr::literal(std::numeric_limits<I>::max());
    if (scenario == "overflow") {
        Grammar g({Sort::Int});
        const auto root=g.add_hole("Root",Sort::Int), inner=g.add_hole("Inner",Sort::Int);
        const auto value=g.add_hole("X",Sort::Int), unit=g.add_hole("One",Sort::Int);
        g.add_leaf(value,Expr::input(0,Sort::Int)); g.add_leaf(unit,one);
        g.add_rule(inner,Op::Add,{value,unit}); g.add_rule(root,Op::Sub,{inner,unit});
        const std::vector<Example> rows{{{top->value()},top->value()}};
        if (action=="math") std::cout << export_sygus(g,root,rows,SygusSemantics::MathematicalInt);
        else if (action=="export") std::cout << export_sygus(g,root,rows);
        else return 6;
        return 0;
    }
    if (scenario == "lazy") {
        Grammar g;
        const auto root=g.add_hole("Root",Sort::Int), bad=g.add_hole("Bad",Sort::Int);
        const auto unit=g.add_hole("Unit",Sort::Int), hi=g.add_hole("Hi",Sort::Int);
        const auto flag=g.add_hole("Flag",Sort::Bool);
        g.add_leaf(unit,one); g.add_leaf(hi,top); g.add_leaf(flag,Expr::literal(false));
        g.add_rule(bad,Op::Add,{hi,unit}); g.add_rule(root,Op::Ite,{flag,bad,unit});
        const std::vector<Example> rows{{{},one->value()}};
        if (action=="export") { std::cout << export_sygus(g,root,rows); return 0; }
        std::string reply((std::istreambuf_iterator<char>(std::cin)),{});
        auto result=import_sygus(g,root,rows,reply);
        return result.status==SearchStatus::Found && result.term->op()==Op::Ite ? 0 : 7;
    }
    return 8;
}

int main(int argc, char** argv) {
    if (argc==2 && std::string_view(argv[1])=="symbolic") return verify_and_learn();
    if (argc==3) return sygus_example(argv[1],argv[2]);
    return 9;
}
