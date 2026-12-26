#include <libdiag/LibDiag.hpp>
#include <liblr/LALR.hpp>
#include <iostream>

using namespace firestone::diag;

namespace {
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(std::string("diag.cpp:") + std::to_string(__LINE__) + ": " #__VA_ARGS__); } while (false)
template<class Exception, class F>
void throws(F f) {
    try { f(); } catch (const Exception&) { return; }
    throw std::runtime_error("expected exception");
}
bool has_edit_error(const EditResult& result, EditError::Code code) {
    return std::any_of(result.errors.begin(), result.errors.end(), [&](const auto& error) { return error.code == code; });
}
void source_and_edits() {
    SourceManager source;
    source.add("a", "ab\r\n\xc3\xa9\n");
    source.add("b", "1234");
    CHECK(source.file("a").line_count() == 3);
    CHECK(source.file("a").line(1) == "ab");
    CHECK(source.file("a").line(2) == "\xc3\xa9");
    CHECK(source.file("a").line(3).empty());
    CHECK(source.file("a").locate(0) == SourceLocation{1, 1});
    CHECK(source.file("a").locate(5) == SourceLocation{2, 2});
    CHECK(source.file("a").locate(7) == SourceLocation{3, 1});
    CHECK(source.slice({"a", 4, 6}) == "\xc3\xa9");
    CHECK(!source.valid({"a", 7, 8}) && !source.valid({"a", 3, 2}) && !source.valid({"z", 0, 0}));
    CHECK(SourceSpan{"a", 0, 2}.overlaps({"a", 1, 3}));
    CHECK(!SourceSpan{"a", 1, 1}.overlaps({"a", 0, 2}));
    throws<std::out_of_range>([&] { (void)source.file("a").line(0); });
    throws<std::out_of_range>([&] { (void)source.file("a").locate(8); });
    throws<std::invalid_argument>([&] { source.add("a", "duplicate"); });

    auto a = make_edit(source, {"a", 0, 2}, "ABC");
    auto b1 = make_edit(source, {"b", 0, 2}, "");
    auto b2 = make_edit(source, {"b", 2, 4}, "XY");
    auto preview = preview_edits(source, {b2, a, b1});
    CHECK(preview && preview.sources->file("a").text() == "ABC\r\n\xc3\xa9\n");
    CHECK(preview.sources->file("b").text() == "XY");
    CHECK(source.file("b").text() == "1234" && source.file("a").revision() == 1);
    CHECK(preview.sources->file("a").revision() == 2 && preview.sources->file("b").revision() == 2);
    auto stale = a; stale.revision = 42;
    CHECK(has_edit_error(apply_edits(source, {b1, stale}), EditError::Code::StaleRevision));
    CHECK(source.file("b").text() == "1234");

    auto branch1 = source, branch2 = source;
    branch1.replace("b", "123X"); branch2.replace("b", "123Y");
    auto branch_edit = make_edit(branch1, {"b", 0, 1}, "z");
    CHECK(has_edit_error(preview_edits(branch2, {branch_edit}), EditError::Code::StaleSnapshot));
    auto unbound = branch_edit; unbound.snapshot.reset();
    CHECK(has_edit_error(preview_edits(branch1, {unbound}), EditError::Code::StaleSnapshot));
    CHECK(preview_edits(branch1, {branch_edit}));
    auto mismatch = a; mismatch.expected = "zz";
    CHECK(has_edit_error(preview_edits(source, {mismatch}), EditError::Code::ExpectedMismatch));
    auto invalid = a; invalid.span.end = 100;
    CHECK(has_edit_error(preview_edits(source, {invalid}), EditError::Code::InvalidSpan));
    auto no_change = a; no_change.replacement = no_change.expected;
    CHECK(has_edit_error(preview_edits(source, {no_change}), EditError::Code::NoChange));
    CHECK(has_edit_error(preview_edits(source, {make_edit(source, {"b", 0, 2}, ""), make_edit(source, {"b", 2, 4}, "1234")}), EditError::Code::NoChange));
    auto insert = make_edit(source, {"b", 2, 2}, "!");

    // Exhaustively compare the sorted conflict detector with the direct
    // pairwise predicate for three edits over a four-byte source.
    std::vector<TextEdit> ranges;
    for (std::size_t begin = 0; begin <= 4; ++begin)
        for (std::size_t end = begin; end <= 4; ++end)
            ranges.push_back(make_edit(source, {"b", begin, end}, "x"));
    for (const auto& x : ranges) for (const auto& y : ranges) for (const auto& z : ranges) {
        const auto conflict = edits_conflict(x.span, y.span) || edits_conflict(x.span, z.span) || edits_conflict(y.span, z.span);
        CHECK(has_edit_error(preview_edits(source, {x, y, z}), EditError::Code::Conflict) == conflict);
    }
    CHECK(has_edit_error(preview_edits(source, {insert, b1}), EditError::Code::Conflict));
    CHECK(has_edit_error(preview_edits(source, {b2, insert}), EditError::Code::Conflict));
    CHECK(has_edit_error(preview_edits(source, {insert, insert}), EditError::Code::Conflict));
    CHECK(has_edit_error(preview_edits(source, {b1, make_edit(source, {"b", 1, 3}, "x")}), EditError::Code::Conflict));
    CHECK(apply_edits(source, {insert}));
    CHECK(source.file("b").text() == "12!34" && source.file("b").revision() == 2);
    CHECK(has_edit_error(preview_edits(source, {b1}), EditError::Code::StaleRevision));

    auto machine = fix("replace a", {a}, Applicability::MachineApplicable);
    CHECK(apply_fix(source, machine));
    CHECK(source.file("a").text().substr(0, 3) == "ABC");
    auto uncertain = fix("change b", {make_edit(source, {"b", 0, 2}, "xx")}, Applicability::MaybeIncorrect);
    throws<std::invalid_argument>([&] { (void)apply_fix(source, uncertain); });
    CHECK(apply_fix(source, uncertain, true));
    auto placeholder = fix("placeholder", {make_edit(source, {"b", 0, 2}, "TODO")}, Applicability::HasPlaceholders);
    throws<std::invalid_argument>([&] { (void)apply_fix(source, placeholder, true); });
}
Diagnostic fixture(const SourceManager& source) {
    auto position = source.file("example").text().size();
    Diagnostic d{"syntax.semicolon", Severity::Error, "missing \";\"\n", SourceSpan{"example", position, position}};
    d.label({"example", 0, 1}, "statement")
     .info(info("expected terminal ';'"))
     .origin({"parsing", info("statement grammar", SourceSpan{"example", 0, 1})})
     .event({EventKind::Failure, info("at end of input", SourceSpan{"example", position, position})})
     .fix(fix("insert semicolon", {make_edit(source, {"example", position, position}, ";")}, Applicability::MachineApplicable))
     .suggest(suggest("alternative repair",
                      {fix("replace statement", {make_edit(source, {"example", 0, 1}, "a;")}, Applicability::MaybeIncorrect)}))
     .suggest(suggest("check the grammar"));
    return d;
}
void engine_and_rendering() {
    SourceManager source;
    source.add("example", "a");
    DiagnosticPolicy policy;
    policy.maximum_reports = 3;
    policy.warnings_as_errors = true;
    policy.overrides["ignore"] = std::nullopt;
    policy.overrides["demote"] = Severity::Info;
    DiagnosticEngine engine(policy);
    engine.registry().add({"warn", Severity::Warning, "default warning", "types", "docs"});
    CHECK(engine.registry().find("warn")->category == "types");
    CHECK(engine.registry().find("other") == nullptr);
    throws<std::invalid_argument>([&] { engine.registry().add({"warn", Severity::Error, "duplicate", "", ""}); });
    throws<std::out_of_range>([&] { (void)engine.report("unknown"); });
    Diagnostics seen;
    engine.add_consumer([&](const auto& d) { seen.push_back(d); });
    CHECK(engine.report("warn") == EmitResult::Accepted);
    CHECK(seen.front().severity == Severity::Error && engine.has_errors());
    CHECK(engine.report("warn") == EmitResult::Duplicate);
    CHECK(engine.emit({"ignore", Severity::Error, "suppressed"}) == EmitResult::Suppressed);
    auto d = fixture(source);
    CHECK(engine.emit(d) == EmitResult::Accepted);
    CHECK(engine.emit(d) == EmitResult::Duplicate);
    auto different = d;
    different.suggest(suggest("more advice"));
    CHECK(engine.emit(different) == EmitResult::Accepted); // distinct evidence retained
    CHECK(engine.emit({"demote", Severity::Error, "too many reports"}) == EmitResult::Limit);
    CHECK(engine.counts().errors == 3 && engine.counts().duplicates == 2);
    CHECK(engine.counts().suppressed == 1 && engine.counts().limited == 1 && seen.size() == 3);
    engine.clear();
    CHECK(engine.diagnostics().empty() && !engine.has_errors() && engine.counts().accepted == 0);
    CHECK(engine.emit({"demote", Severity::Error, "remapped"}) == EmitResult::Accepted);
    CHECK(!engine.has_errors() && engine.diagnostics()[0].severity == Severity::Info);
    policy.minimum = Severity::Warning;
    engine.set_policy(policy);
    CHECK(engine.emit({"info", Severity::Info, "below minimum"}) == EmitResult::Suppressed);
    auto text = render_text(d, source);
    CHECK(text.find("example:1:2: error[syntax.semicolon]") != std::string::npos);
    CHECK(text.find("machine-applicable") != std::string::npos && text.find("alternative repair") != std::string::npos);
    CHECK(text.find("origin parsing") != std::string::npos && text.find("failure: at end") != std::string::npos);
    CHECK(display_text("\x1b[31m") == "\\x1b[31m");
    CHECK(render_location(source, {"missing", 3, 7}).find("[bytes 3,7)") != std::string::npos);
    auto json = render_json(d, source);
    CHECK(json.find("\\u000a") != std::string::npos && json.find("\\\";\\\"") != std::string::npos);
    CHECK(json.find("\"byte_column\":2") != std::string::npos);
    CHECK(json.find("\"replacement\":\";\"") != std::string::npos);
    CHECK(json.find("\"provenance\"") != std::string::npos);
    auto unicode = Diagnostic{"unicode", Severity::Info, "caf\xc3\xa9"};
    CHECK(render_json(unicode, source).find("caf\xc3\xa9") != std::string::npos);
    auto bad = Diagnostic{"bad", Severity::Error, std::string("\xc0\xaf", 2)};
    throws<std::invalid_argument>([&] { (void)render_json(bad, source); });
}
void adapters() {
    SourceManager source;
    source.add("example", "a");
    auto front = from_front({{"example", 0, 1}, "frontend report"});
    CHECK(front.primary == SourceSpan{"example", 0, 1} && front.severity == Severity::Error);
    CHECK(!from_front({{}, "no location"}).primary);
    auto ir = from_ir({"type", "bad type", 3, 4}, [](auto node, auto instruction) -> std::optional<SourceSpan> {
        CHECK(node == 3 && instruction == 4); return SourceSpan{"example", 0, 1};
    });
    CHECK(ir.primary && ir.information.size() == 2 && ir.code == "type");
    using namespace firestone::lr;
    LRDiagState state{};
    state.phase = LRDiagPhase::syntactic;
    state.source = source.file("example").text();
    state.byteBegin = state.byteEnd = 1;
    LRDiagAction action{LRDiagSeverity::loud_patch, "missing semicolon", LRBytePatch{1, 1, ";"}, "insert a token"};
    auto diagnostic = from_lr(state, action, source, "example");
    CHECK(diagnostic && diagnostic->fixes.size() == 1 && diagnostic->suggestions.size() == 1);
    CHECK(diagnostic->fixes[0].applicability == Applicability::MaybeIncorrect);
    CHECK(preview_fix(source, diagnostic->fixes[0]).sources->file("example").text() == "a;");
    action.severity = LRDiagSeverity::silent_patch;
    CHECK(!from_lr(state, action, source, "example"));
    action.severity = LRDiagSeverity::error;
    CHECK(from_lr(state, action, source, "example")->fixes.empty());
    action.severity = LRDiagSeverity::warning;
    state.source = "different";
    CHECK(from_lr(state, action, source, "example")->fixes.empty());
    state.source = "a";
    action.patch = LRTokenPatch{1, 1, {}};
    CHECK(from_lr(state, action, source, "example")->information.size() == 1);
    action = {LRDiagSeverity::patch, "", LRBytePatch{1, 1, ";"}, ""};
    CHECK(!from_lr(state, action, source, "example"));
    action.suggestion = "insert a token";
    CHECK(from_lr(state, action, source, "example")->fixes.size() == 1);
}
RepairValidator parser_validator() {
    using namespace firestone::lr;
    auto grammar = readEBNF("statement = 'a' ';';");
    auto a = grammar.findTerminal("a").value();
    auto semi = grammar.findTerminal(";").value();
    return [parser = LRParser(grammar), a, semi](const auto&, const SourceManager& result, const auto&, const auto&) {
        std::vector<Symbol> tokens;
        for (char c : result.file("example").text()) {
            if (c == 'a') tokens.push_back(a);
            else if (c == ';') tokens.push_back(semi);
            else return ValidationEvidence{ValidationStatus::Fail, "lexer rejected byte"};
        }
        return parser.parse(tokens) ? ValidationEvidence{ValidationStatus::Pass, "LR parser accepted"} :
                                      ValidationEvidence{ValidationStatus::Fail, "LR parser rejected"};
    };
}
RepairReport repairs(SourceManager& source, const Diagnostic& d) {
    RepairEngine engine;
    engine.add_provider("fixits", diagnostic_fix_provider());
    engine.add_provider("broken", [](const auto&, const auto&, std::size_t) -> std::vector<RepairCandidate> {
        throw std::runtime_error("provider failure");
    });
    engine.add_provider("other", [](const SourceManager& s, const auto&, std::size_t) {
        auto stale = make_edit(s, {"example", 1, 1}, ";"); stale.revision = 999;
        return std::vector<RepairCandidate>{
            {"bad", fix("bad insertion", {make_edit(s, {"example", 1, 1}, "x")}), 0},
            {"stale", fix("stale edit", {stale}), 0},
            {"placeholder", fix("placeholder", {make_edit(s, {"example", 1, 1}, "TODO")}, Applicability::HasPlaceholders), 0}
        };
    });
    engine.add_validator("parse", parser_validator());
    engine.add_validator("check", [](const auto& before, const auto& after, const auto&, const auto&) {
        CHECK(before.file("example").text() == "a");
        CHECK(after.file("example").text() == "a;");
        return ValidationEvidence{ValidationStatus::Pass, "required content present"};
    });
    throws<std::invalid_argument>([&] { engine.add_validator("check", parser_validator()); });
    auto report = engine.repair(source, d);
    CHECK(report.candidates.size() == 5 && report.provider_issues.size() == 1);
    CHECK(report.validation_calls == 5);
    CHECK(report.candidates[0].candidate.id == "fix:0" && report.candidates[0].state == RepairState::Validated);
    CHECK(report.candidates[1].state == RepairState::Validated);
    CHECK(report.candidates[2].state == RepairState::Rejected);
    CHECK(source.file("example").text() == "a");
    CHECK(engine.repair(source, d, {0, 1}).candidate_limit_reached);
    auto bounded = engine.repair(source, d, {1, 1});
    CHECK(bounded.candidate_limit_reached && bounded.validation_limit_reached);
    CHECK(bounded.candidates.front().state == RepairState::Inconclusive);
    CHECK(engine.repair(source, d, {8, 0}).validation_calls == 0);

    auto candidate = report.candidates.front().candidate;
    CHECK(RepairEngine{}.validate(source, d, candidate).state == RepairState::Unverified);
    RepairEngine unknown;
    unknown.add_validator("unknown", [](const auto&, const auto&, const auto&, const auto&) {
        return ValidationEvidence{ValidationStatus::Unknown, "not enough evidence"};
    });
    CHECK(unknown.validate(source, d, candidate).state == RepairState::Inconclusive);
    unknown.add_validator("fail", [](const auto&, const auto&, const auto&, const auto&) {
        return ValidationEvidence{ValidationStatus::Fail, "failed"};
    });
    CHECK(unknown.validate(source, d, candidate).state == RepairState::Rejected);
    RepairEngine thrown;
    thrown.add_validator("throw", [](const auto&, const auto&, const auto&, const auto&) -> ValidationEvidence {
        throw std::runtime_error("unavailable");
    });
    CHECK(thrown.validate(source, d, candidate).state == RepairState::Inconclusive);
    CHECK(!unknown.apply_repair(source, d, candidate).applied);
    auto uncertain = report.candidates[1].candidate;
    CHECK(!engine.apply_repair(source, d, uncertain).applied);
    auto accepted = engine.apply_repair(source, d, candidate);
    CHECK(accepted.applied && source.file("example").text() == "a;");
    CHECK(!engine.apply_repair(source, d, candidate).applied); // stale
    CHECK(render_repair(report.candidates[0]).find("validated") != std::string::npos);
    return report;
}
void repair_snapshot_consistency() {
    SourceManager source;
    source.add("example", "a");
    source.add("dependency", "original");
    auto diagnostic = fixture(source);
    auto candidate = RepairCandidate{"insert", diagnostic.fixes.front(), 1};
    RepairEngine engine;
    engine.add_validator("dependency", [&](const auto& before, const auto& after, const auto&, const auto&) {
        CHECK(before.file("dependency").text() == "original");
        CHECK(after.file("example").text() == "a;");
        source.replace("dependency", "changed");
        CHECK(before.file("dependency").text() == "original");
        return ValidationEvidence{ValidationStatus::Pass, "passed on original dependency"};
    });
    const auto result = engine.apply_repair(source, diagnostic, candidate);
    CHECK(!result.applied && result.evaluation.state == RepairState::Inconclusive);
    CHECK(result.evaluation.validation.size() == 1);
    CHECK(result.evaluation.validation.front().evidence.status == ValidationStatus::Pass);
    CHECK(source.file("example").text() == "a");
    CHECK(source.file("dependency").text() == "changed");

    Diagnostic edit_only{"edit", Severity::Info, "edit"};
    edit_only.fix(candidate.proposal);
    SourceManager equivalent;
    equivalent.add("example", "a");
    CHECK(render_json(edit_only, equivalent).find("\"byte_column\":2") != std::string::npos);
    equivalent.replace("example", "\na");
    const auto stale_json = render_json(edit_only, equivalent);
    CHECK(stale_json.find("\"begin\":1,\"end\":1") != std::string::npos);
    CHECK(stale_json.find("\"byte_column\"") == std::string::npos);
    CHECK(render_text(edit_only, equivalent).find("example:[bytes 1,1)") != std::string::npos);

    candidate.proposal.applicability = static_cast<Applicability>(255);
    RepairReport malformed;
    malformed.candidates.push_back(engine.validate(source, diagnostic, candidate));
    CHECK(malformed.candidates.front().state == RepairState::Rejected);
    CHECK(render_json(malformed, source).find("\"applicability\":\"invalid\"") != std::string::npos);
}
}

int main(int argc, char** argv) {
    try {
        SourceManager source;
        source.add("example", "a");
        auto diagnostic = fixture(source);
        auto original = source;
        auto report = repairs(source, diagnostic);
        if (argc > 1 && std::string(argv[1]) == "--json") {
            std::cout << render_json(diagnostic, original) << '\n' << render_json(report, original) << '\n';
            return 0;
        }
        source_and_edits();
        engine_and_rendering();
        adapters();
        repair_snapshot_consistency();
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
