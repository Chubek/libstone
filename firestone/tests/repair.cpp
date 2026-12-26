#include <libdiag/Adapters.hpp>
#include <librepair/LibRepair.hpp>
#include <libsema/SymCheck.hpp>
#include <iostream>

using namespace firestone;
using namespace firestone::repair;
using diag::ValidationStatus;

namespace {
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(std::string("repair.cpp:") + std::to_string(__LINE__) + ": " #__VA_ARGS__); } while (false)
template<class F> void invalid(F f) {
    try { f(); } catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected invalid_argument");
}
void names_and_rules() {
    CHECK(edit_distance("coutn", "count").distance == 1);
    CHECK(edit_distance("coutn", "count", 100, false).distance == 2);
    CHECK(edit_distance("kitten", "sitting").distance == 3);
    CHECK(edit_distance("", "abc").distance == 3);
    CHECK(!edit_distance("abcdef", "abcdef", 5).distance);
    CHECK(edit_distance("a", "b", 1).distance == 1);
    sema::SymbolTable symbols;
    symbols.declare(0, {"count", ir::Type::integer(), false, 1});
    auto child = symbols.child(0);
    symbols.declare(child, {"court", ir::Type::pointer(), false, 2});
    auto visible = visible_names(symbols, child);
    CHECK(visible.size() == 2);
    diag::SourceManager source; source.add("main", "coutn");
    diag::SourceSpan span{"main", 0, 5};
    auto report = repair_typo(source, span, visible, {2, ir::Type::integer(), false});
    CHECK(report.status == SearchStatus::Found && report.results.size() == 1);
    CHECK(report.results[0].proposal.edits[0].replacement == "count");
    CHECK(repair_typo(source, span, visible, {2, ir::Type::integer(), false}, {0, 10, 100, 3, 10}).status == SearchStatus::Limit);
    CHECK(repair_typo(source, span, visible, {2, ir::Type::integer(), false}, {5, 0, 100, 3, 10}).status == SearchStatus::Limit);
    diag::Diagnostic diagnostic("name.undefined", diag::Severity::Error, "undefined", span);
    diag::RepairEngine engine;
    engine.add_provider("typo", typo_provider([visible](const auto&, const auto&) { return visible; },
                                             {2, ir::Type::integer(), false}));
    engine.add_validator("expected", [](const auto&, const auto& changed, const auto&, const auto&) {
        return diag::ValidationEvidence{changed.file("main").text() == "count" ? ValidationStatus::Pass : ValidationStatus::Fail, "resolved"};
    });
    auto candidates = engine.repair(source, diagnostic);
    CHECK(candidates.candidates.size() == 1 && candidates.candidates[0].state == diag::RepairState::Validated);
    CHECK(source.file("main").text() == "coutn");
    RuleBank rules;
    rules.add(literal_rule("rename", "name.undefined", "coutn", "count", "resolve typo", diag::Applicability::MachineApplicable));
    invalid([&] { rules.add(literal_rule("rename", "name.undefined", "coutn", "count", "duplicate")); });
    CHECK(rules.propose(source, diagnostic).results.size() == 1);
    CHECK(rules.propose(source, {"different", diag::Severity::Error, "undefined", span}).results.empty());
    CHECK(rules.propose(source, {"name.undefined", diag::Severity::Error, "undefined", diag::SourceSpan{"main", 0, 3}}).results.empty());
    auto rule_provider = rules.provider();
    CHECK(rule_provider(source, diagnostic, 1).size() == 1);
}
void semantic_repair_pipeline() {
    diag::SourceManager source;
    source.add("main", "cot");
    const diag::SourceSpan name{"main", 0, 3};
    sema::SymbolTable symbols;
    const auto integer_type = ir::Type::integer();
    symbols.declare(0, {"cat", integer_type, false, 1});
    symbols.declare(0, {"cut", ir::Type::floating(), false, 2});

    DiagnosticAnalyzer analyze = [&](const diag::SourceManager& snapshot) -> std::optional<diag::Diagnostics> {
        ir::Instruction use{ir::Opcode::Copy, ir::ValueId{0}, integer_type,
                            {ir::Operand::named(std::string(snapshot.slice(name)), integer_type)}, {}, {}, {}};
        diag::Diagnostics diagnostics;
        for (const auto& issue : sema::check_symbols(use, symbols)) {
            diagnostics.push_back(diag::from_ir(issue, [&](auto, auto) { return name; }));
        }
        return diagnostics;
    };
    const auto initial = analyze(source);
    CHECK(initial && initial->size() == 1 && initial->front().code == "symbol.undefined");

    RuleBank rules;
    rules.add(literal_rule("wrong_type", "symbol.undefined", "cot", "cut", "use cut",
                           diag::Applicability::MachineApplicable));
    rules.add(literal_rule("matching_type", "symbol.undefined", "cot", "cat", "use cat",
                           diag::Applicability::MachineApplicable));
    diag::RepairEngine engine;
    engine.add_provider("rules", rules.provider());
    engine.add_validator("semantic diagnostics", diagnostic_regression_validator(analyze));

    const auto& diagnostic = initial->front();
    auto report = engine.repair(source, diagnostic);
    CHECK(report.candidates.size() == 2);
    CHECK(report.candidates[0].state == diag::RepairState::Validated);
    CHECK(report.candidates[0].candidate.proposal.edits.front().replacement == "cat");
    CHECK(report.candidates[1].state == diag::RepairState::Rejected);
    CHECK(report.candidates[1].candidate.proposal.edits.front().replacement == "cut");
    CHECK(source.file("main").text() == "cot");
    CHECK(!engine.apply_repair(source, diagnostic, report.candidates[1].candidate).applied);
    CHECK(source.file("main").text() == "cot");
    CHECK(engine.apply_repair(source, diagnostic, report.candidates[0].candidate).applied);
    CHECK(source.file("main").text() == "cat" && analyze(source)->empty());
}
void tokens_and_rewrites() {
    auto grammar = lr::readEBNF("statement = 'a' ';' | 'b' ';';");
    lr::LRParser parser(grammar);
    auto a = grammar.findTerminal("a").value(), b = grammar.findTerminal("b").value(), semi = grammar.findTerminal(";").value();
    auto report = repair_tokens(parser, {a}, {a, b, semi});
    CHECK(report.status == SearchStatus::Found && report.edit_cost == 1 && report.minimum_cost_known);
    CHECK(report.results == std::vector<Tokens>{{a, semi}});
    auto empty = repair_tokens(parser, {}, {a, b, semi});
    CHECK(empty.edit_cost == 2 && empty.results.size() == 2 && empty.minimum_cost_known);
    CHECK(repair_tokens(parser, {a, semi}, {a, b, semi}).status == SearchStatus::AlreadyValid);
    CHECK(repair_tokens(parser, {a}, {semi}, {64, 1, 1000, 3, 10}).status == SearchStatus::Limit);
    CHECK(repair_tokens(parser, {}, {a, b, semi}, {64, 100, 1000, 1, 10}).status == SearchStatus::Exhausted);
    invalid([&] { (void)repair_tokens(parser, {grammar.eof()}, {a}); });
    diag::SourceManager source; source.add("main", "a");
    diag::Diagnostic d("syntax", diag::Severity::Error, "expected semicolon", diag::SourceSpan{"main", 1, 1});
    auto provider = token_provider(parser, [=](const auto&, const auto&) -> std::optional<TokenRepairTask> {
        return TokenRepairTask{{"main", 0, 1}, {a}, {semi}, [=](const Tokens& tokens) -> std::optional<std::string> {
            std::string result;
            for (auto token : tokens) {
                if (token == a) result += 'a'; else if (token == semi) result += ';'; else return {};
            }
            return result;
        }};
    });
    auto result = provider(source, d, 4);
    CHECK(result.size() == 1 && result.front().proposal.edits.front().replacement == "a;");
    diag::RepairEngine engine; engine.add_provider("tokens", provider);
    engine.add_validator("parse", [=](const auto&, const auto& after, const auto&, const auto&) {
        Tokens tokens;
        for (auto c : after.file("main").text()) {
            if (c == 'a') tokens.push_back(a); else if (c == ';') tokens.push_back(semi);
            else return diag::ValidationEvidence{ValidationStatus::Fail, "lexical"};
        }
        return diag::ValidationEvidence{parser.accepts(tokens) ? ValidationStatus::Pass : ValidationStatus::Fail, "parsed"};
    });
    CHECK(engine.repair(source, d).candidates.front().state == diag::RepairState::Validated);

    auto filtered = token_provider(parser, [=](const auto&, const auto&) -> std::optional<TokenRepairTask> {
        return TokenRepairTask{{"main", 0, 1}, {a}, {a, b, semi}, [=](const Tokens& tokens) -> std::optional<std::string> {
            if (tokens == Tokens{b, semi}) return "b;";
            return {};
        }};
    });
    auto deeper = filtered(source, d, 1);
    CHECK(deeper.size() == 1 && deeper.front().cost == 2);
    CHECK(deeper.front().proposal.edits.front().replacement == "b;");

    source.replace("main", "a+0");
    auto term = rewrite::parse("(+ a 0)");
    std::vector<rewrite::Rule> rules{{"zero", rewrite::parse("(+ ?x 0)"), rewrite::parse("?x")},
                                     {"guard", rewrite::parse("(+ ?x 0)"), rewrite::parse("other"),
                                      [](const auto&) { return false; }}};
    auto printer = [](const rewrite::Term& t) -> std::optional<std::string> {
        if (t.children.empty()) return t.op;
        return {};
    };
    auto rewrites = repair_rewrites(source, {{{"main", 0, 3}, term}}, rules, printer);
    CHECK(rewrites.status == SearchStatus::Found && rewrites.results.size() == 1);
    CHECK(rewrites.results[0].proposal.edits[0].replacement == "a");
    CHECK(term == rewrite::parse("(+ a 0)"));
    CHECK(repair_rewrites(source, {{{"main", 0, 3}, term}}, rules, printer, {64, 10, 0, 3, 10}).status == SearchStatus::Limit);
}
void localization_and_constraints() {
    std::vector<CoverageCase> coverage{{false, {"bug", "common"}}, {false, {"bug"}},
                                       {true, {"common", "safe"}}, {true, {"safe"}}};
    for (auto metric : {SpectrumMetric::Ochiai, SpectrumMetric::Tarantula, SpectrumMetric::Jaccard, SpectrumMetric::DStar2}) {
        auto ranks = localize_faults(coverage, metric);
        CHECK(ranks.size() == 3 && ranks[0].id == "bug" && ranks[0].failing_hits == 2);
        CHECK(ranks.back().id == "safe" && ranks.back().score == 0);
    }
    CHECK(localize_faults({{true, {"x"}}}).empty());
    std::vector<RepairConstraint> constraints{{"hard", 1, true}, {"expensive", 5, false}, {"cheap", 1, false}};
    auto oracle = [](const std::vector<std::string>& disabled) {
        CHECK(std::find(disabled.begin(), disabled.end(), "hard") == disabled.end());
        return diag::ValidationEvidence{disabled.empty() ? ValidationStatus::Fail : ValidationStatus::Pass, "consistent"};
    };
    auto report = localize_constraints(constraints, oracle);
    CHECK(report.status == SearchStatus::Found && report.minimum_proven && report.results.size() == 1);
    CHECK(report.results[0].disabled == std::vector<std::string>{"cheap"} && report.results[0].cost == 1);
    auto unknown = localize_constraints(constraints, [](const auto& disabled) {
        if (disabled.empty()) return diag::ValidationEvidence{ValidationStatus::Fail, "conflict"};
        if (disabled == std::vector<std::string>{"cheap"}) return diag::ValidationEvidence{ValidationStatus::Unknown, "timeout"};
        return diag::ValidationEvidence{ValidationStatus::Pass, "consistent"};
    });
    CHECK(unknown.status == SearchStatus::Unknown && !unknown.minimum_proven && !unknown.results.empty());
    auto tied = localize_constraints({{"first", 1, false}, {"second", 1, false}}, oracle,
                                     {1, 100, 100, 3, 10});
    CHECK(tied.status == SearchStatus::Limit && tied.minimum_proven && tied.results.size() == 1);
    CHECK(localize_constraints(constraints, oracle, {64, 1, 100, 3, 10}).status == SearchStatus::Limit);
    CHECK(localize_constraints({{"hard", 1, true}}, oracle).status == SearchStatus::Exhausted);
    CHECK(localize_constraints(constraints, [](const auto&) { return diag::ValidationEvidence{ValidationStatus::Pass, "consistent"}; }).status == SearchStatus::AlreadyValid);
    invalid([&] { (void)localize_constraints({{"x", 0, false}}, oracle); });

    diag::SourceManager sources; sources.add("source", "bad");
    diag::Diagnostic d("type", diag::Severity::Error, "conflict", diag::SourceSpan{"source", 0, 3});
    auto provider = constraint_provider([constraints, oracle](const auto& snapshot, const auto&) -> std::optional<ConstraintRepairTask> {
        auto edit = diag::make_edit(snapshot, {"source", 0, 3}, "good");
        return ConstraintRepairTask{constraints, oracle, [edit](const auto& relaxation) -> std::optional<diag::FixIt> {
            if (relaxation.disabled != std::vector<std::string>{"expensive"}) return {};
            return diag::fix("repair conflicting type expression", {edit}, diag::Applicability::MachineApplicable);
        }};
    });
    auto candidates = provider(sources, d, 4);
    CHECK(candidates.size() == 1 && candidates[0].cost == 5);
    CHECK(candidates[0].proposal.applicability == diag::Applicability::MaybeIncorrect);
    CHECK(diag::preview_fix(sources, candidates[0].proposal).sources->file("source").text() == "good");
}
void mutation_and_minimize() {
    diag::SourceManager source; source.add("main", "a b"); source.add("other", "c");
    diag::Diagnostic d("mutation", diag::Severity::Error, "change", diag::SourceSpan{"main", 0, 1});
    std::vector<MutationSite> sites{{"x", {"main", 0, 1}, {"X", "X", "a"}}, {"y", {"main", 2, 3}, {"Y"}}};
    auto report = mutate_sites(source, sites);
    CHECK(report.status == SearchStatus::Found && report.results.size() == 3);
    auto combined = std::find_if(report.results.begin(), report.results.end(), [](const auto& c) { return c.proposal.edits.size() == 2; });
    CHECK(combined != report.results.end() && combined->cost == 2);
    auto preview = diag::preview_fix(source, combined->proposal);
    CHECK(preview && preview.sources->file("main").text() == "X Y");
    auto required = sites; required[0].optional = required[1].optional = false;
    CHECK(mutate_sites(source, required).results.size() == 1);
    CHECK(mutate_sites(source, sites, {64, 100, 1000, 1, 10}).results.size() == 2);
    CHECK(mutate_sites(source, sites, {64, 100, 0, 3, 10}).status == SearchStatus::Limit);
    auto overlapping = sites; overlapping[1].span = {"main", 0, 2};
    CHECK(mutate_sites(source, overlapping).results.size() == 2);
    auto multi = sites; multi[1].span = {"other", 0, 1};
    CHECK(mutate_sites(source, multi).results.size() == 3);
    auto validate = [](const auto&, const auto& changed, const auto&, const auto&) {
        return diag::ValidationEvidence{changed.file("main").text().front() == 'X' ? ValidationStatus::Pass : ValidationStatus::Fail, "target behavior"};
    };
    auto reduced = minimize_repair(source, d, *combined, validate);
    CHECK(reduced.status == SearchStatus::Found && reduced.single_edit_minimal && reduced.candidate->proposal.edits.size() == 1);
    CHECK(diag::preview_fix(source, reduced.candidate->proposal).sources->file("main").text() == "X b");
    auto limited = minimize_repair(source, d, *combined, validate, 1);
    CHECK(limited.status == SearchStatus::Limit && limited.candidate->proposal.edits.size() == 2 && !limited.single_edit_minimal);
    CHECK(source.file("main").text() == "a b");
    const auto same_fix = diag::fix("change first byte", {diag::make_edit(source, {"main", 0, 1}, "X")});
    auto equivalent = compose_repairs(source, {{"site", {{"expensive", same_fix, 5}, {"cheap", same_fix, 1}}, false}});
    CHECK(equivalent.results.size() == 1 && equivalent.results.front().cost == 1);

    auto diagnostic_validator = diagnostic_regression_validator([](const auto& s) -> std::optional<diag::Diagnostics> {
        diag::Diagnostics out;
        if (s.file("main").text().front() != 'X') out.emplace_back("mutation", diag::Severity::Error, "change");
        return out;
    });
    CHECK(diagnostic_validator(source, *preview.sources, d, *combined).status == ValidationStatus::Pass);
    auto cases = case_validator({{"unknown", [](const auto&) { return diag::ValidationEvidence{ValidationStatus::Unknown, "missing"}; }},
                                  {"fail", [](const auto&) { return diag::ValidationEvidence{ValidationStatus::Fail, "failed"}; }}});
    CHECK(cases(source, *preview.sources, d, *combined).status == ValidationStatus::Fail);
}
Scalar integer(std::int64_t n) { return Scalar{n}; }
void expressions() {
    ExpressionTask task;
    task.variables = {{"a", ScalarType::Integer}, {"b", ScalarType::Integer}};
    task.constants.clear();
    task.operators = {ir::Opcode::Gt, ir::Opcode::Select};
    task.examples = {{{integer(3), integer(1)}, integer(3)}, {{integer(1), integer(3)}, integer(3)},
                     {{integer(-3), integer(-1)}, integer(-1)}, {{integer(0), integer(0)}, integer(0)}};
    auto result = synthesize_expression(task, {64, 4096, 100000, 3, 10});
    CHECK(result.status == SearchStatus::Found && !result.results.empty());
    CHECK(result.results.front().text.find('?') != std::string::npos && result.results.front().nodes == 6);
    CHECK(result.results.front().observations == std::vector<Scalar>({integer(3), integer(3), integer(-1), integer(0)}));
    CHECK(synthesize_expression(task, {64, 100, 1, 3, 10}).status == SearchStatus::Limit);
    task.maximum_nodes = 2;
    CHECK(synthesize_expression(task).results.empty());
    ExpressionTask overflow;
    overflow.variables = {{"x", ScalarType::Integer}};
    overflow.constants = {integer(1)};
    overflow.operators = {ir::Opcode::Add};
    overflow.maximum_nodes = 3;
    overflow.examples = {{{integer(std::numeric_limits<std::int64_t>::max())}, integer(0)}, {{integer(1)}, integer(2)}};
    CHECK(synthesize_expression(overflow).results.empty());
    overflow.examples.clear(); invalid([&] { (void)synthesize_expression(overflow); });

    ExpressionTask arithmetic;
    arithmetic.variables = {{"x", ScalarType::Integer}};
    arithmetic.constants = {integer(1)};
    arithmetic.operators = {ir::Opcode::Add, ir::Opcode::Sub};
    arithmetic.examples = {{{integer(1)}, integer(2)}, {{integer(5)}, integer(6)}, {{integer(-2)}, integer(-1)}};
    diag::SourceManager source; source.add("expr", "x");
    diag::Diagnostic d("wrong", diag::Severity::Error, "wrong expression", diag::SourceSpan{"expr", 0, 1});
    auto provider = expression_provider([arithmetic](const auto&, const auto&) -> std::optional<ExpressionRepairTask> {
        return ExpressionRepairTask{{"expr", 0, 1}, arithmetic};
    });
    auto candidates = provider(source, d, 4);
    CHECK(!candidates.empty() && candidates[0].proposal.edits[0].replacement.find('+') != std::string::npos);
    CHECK(source.file("expr").text() == "x");

    ExpressionTask equivalent;
    equivalent.variables = {{"x", ScalarType::Integer}, {"y", ScalarType::Integer}};
    equivalent.examples = {{{integer(3), integer(3)}, integer(3)}, {{integer(4), integer(4)}, integer(4)}};
    auto alternate = expression_provider([equivalent](const auto&, const auto&) -> std::optional<ExpressionRepairTask> {
        return ExpressionRepairTask{{"expr", 0, 1}, equivalent};
    })(source, d, 1);
    CHECK(alternate.size() == 1 && alternate.front().cost == 1);
    CHECK(alternate.front().proposal.edits.front().replacement == "y");
}
}
int main() {
    try { names_and_rules(); semantic_repair_pipeline(); tokens_and_rewrites(); localization_and_constraints(); mutation_and_minimize(); expressions(); return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
