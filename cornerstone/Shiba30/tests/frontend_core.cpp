#include <shiba30/frontend.hpp>
#include <cassert>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace shiba30::frontend;
namespace {
template<class Fn> void throws(Fn&& f, std::string_view message) {
    try { f(); }
    catch (const profile_error& e) { assert(std::string_view(e.what()).find(message) != std::string_view::npos); return; }
    assert(!"expected profile_error");
}
int mini_parser(sh_context* c, const sh_request* r, void* raw) {
    auto* calls = static_cast<int*>(raw);
    if (++*calls != 1) return sh_fail(c, "parser service did not get fresh state");
    if (r->size == 0) return sh_fail(c, "expected number");
    std::string value(static_cast<const char*>(r->data), r->size);
    for (char ch : value) {
        if (ch >= '0' && ch <= '9') continue;
        if (!sh_diag_report(c, "mini.expected-number", "expected decimal digits", 1,
                            0, r->size, nullptr, 0)) return 0;
        return sh_fail(c, "expected number");
    }
    sh_node atom{"mini.literal", value.c_str(), 0, r->size, nullptr, 0};
    auto child = sh_add(c, SH_AST, &atom);
    if (child == SH_NONE) return 0;
    sh_node root{"mini.program", "", 0, r->size, &child, 1};
    auto id = sh_add(c, SH_AST, &root);
    return id != SH_NONE && sh_set_root(c, SH_AST, id);
}
sh_semantic_state mini_model(sh_context* c, void*) {
    sh_node root{};
    if (!sh_get(c, SH_AST, sh_root(c, SH_AST), &root) || root.count != 1)
        return SH_SEMANTIC_INVALID;
    sh_node literal{};
    if (!sh_get(c, SH_AST, root.children[0], &literal)) return SH_SEMANTIC_INVALID;
    if (std::string_view(literal.text) == "999") {
        sh_semantic_emit(c, root.children[0], "mini.range", "literal out of range", 0);
        return SH_SEMANTIC_INVALID;
    }
    sh_semantic_type type{"mini.integer", 0, 0, 0, 0, 0};
    return sh_semantic_publish_type(c, root.children[0], &type)
           ? SH_SEMANTIC_CHECKED : SH_SEMANTIC_INVALID;
}

int repair_provider(void* raw, const sh_repair_request* r, std::size_t remaining,
                    sh_repair_emit emit, void* target) {
    if (!remaining) return 1;
    const auto& replacement = *static_cast<const std::string*>(raw);
    sh_repair_edit edit{r->begin, r->end, replacement.data(), replacement.size()};
    sh_repair_proposal proposal{"mini-digits","replace with digits",&edit,1,1,
                                  SH_REPAIR_MAYBE_INCORRECT};
    return emit(target, &proposal);
}

registry make_registry() {
    auto r = core_registry();
    service parser{"mini.parser", role::parser, {}, {}};
    parser.install_scoped = [](sh_context* c, lifetime& owner) {
        auto calls = owner.make<int>(0);
        return sh_register(c, SH_LANGUAGE, "mini", mini_parser, calls) &&
               sh_set_language(c, "mini");
    };
    r.add_service(std::move(parser));
    r.add_service({"mini.ast", role::ast, {"mini.parser"}, [](sh_context* c) {
        return sh_contract(c, "mini.program", 1, 1) &&
               sh_contract(c, "mini.literal", 0, 0) &&
               sh_contract_child(c, "mini.program", 0, "mini.literal", nullptr);
    }});
    r.add_service({"mini.model", role::semantic, {"mini.parser"}, [](sh_context* c) {
        return sh_semantic_register(c, "mini", mini_model, nullptr) &&
               sh_semantic_select(c, "mini");
    }});
    r.add_service({"mini.messages", role::diagnostics, {"core.diagnostics"}, [](sh_context* c) {
        sh_diag_descriptor desc{"mini.expected-number", "Expected decimal digits", "syntax", "", SH_DIAG_ERROR};
        return sh_diag_register(c, &desc);
    }});
    service repair{"mini.repair", role::repair, {"mini.messages"}, {}};
    repair.install_scoped = [](sh_context* c, lifetime& owner) {
        return sh_repair_add_provider(c, "mini.replace", repair_provider,
                                      owner.make<std::string>("42"));
    };
    r.add_service(std::move(repair));

    profile p;
    p.name = "mini";
    p.base = "ShibaCore";
    p.services = {{role::parser, "mini.parser"}, {role::ast, "mini.ast"},
                  {role::semantic, "mini.model"}};
    p.extensions = {"mini.messages","mini.repair"};
    r.add_profile(std::move(p));
    r.validate();
    return r;
}

void c23() {
    auto r = core_registry();
    r.validate();
    auto plan = r.resolve("c23");
    assert(plan.preprocess == preprocessing::c23);
    assert(plan.lineage == (std::vector<std::string>{"ShibaCore", "c23"}));
    assert(plan.services.at(role::parser) == "c23.parser");
    assert(plan.services.at(role::preprocessor) == "c23.preprocessor");
    auto syntax = r.compile("c23", "int f(void) { return 1; }");
    assert(syntax.ok() && syntax.semantic_status() == SH_SEMANTIC_NOT_RUN);
    options checked;
    checked.semantic = true;
    auto valid = r.compile("c23", "int f(void) { return 1; }", "valid.c", checked);
    assert(valid.ok() && valid.semantic_status() == SH_SEMANTIC_CHECKED);
    auto invalid = r.compile("c23", "void f(void) { return 1; }", "invalid.c", checked);
    assert(!invalid.ok() && invalid.diagnostics().has_errors());
    options pp;
    pp.target = "source"; pp.format = "raw";
    auto prepared = r.compile("c23", "#define A 3\nA\n", "input.c", pp);
    assert(prepared.ok() && prepared.output().find("3") != std::string::npos);

    profile derived;
    derived.name = "c23.double";
    derived.base = "c23";
    r.add_service({"double.atx", role::extension, {"c23.parser"}, [](sh_context* c) {
        return sh_atx(c, SH_STATEMENT, "double_st", "Double = 'twice' '@number' ';';");
    }});
    derived.extensions = {"double.atx"};
    r.add_profile(std::move(derived));
    auto extended = r.compile("c23.double", "void f(void) { twice 7; }");
    assert(extended.ok() && extended.tree().find("double_st").size() == 1);
    auto unextended = r.compile("c23", "void f(void) { twice 7; }");
    assert(!unextended.ok()); // extension is profile-local
}

void derivation() {
    auto r = make_registry();
    auto t = r.compile("mini","42","answer.mini");
    assert(t.ok() && t.semantic_status() == SH_SEMANTIC_CHECKED);
    auto moved = std::move(t);
    assert(!t.ok() && !t.native());
    throws([&]{ (void)t.output(); }, "moved-from");
    t = std::move(moved);
    assert(t.tree().get(t.tree().root()).kind == "mini.program");
    auto lit = t.tree().find("mini.literal").at(0);
    sh_semantic_type type{};
    assert(sh_semantic_type_at(t.native(), lit, &type));
    assert(std::string_view(type.spelling) == "mini.integer");
    options graph; graph.target = "graph";
    auto t2 = r.compile("mini","123","again.mini",graph);
    assert(t2.ok() && t2.tree().instructions().size() == 2);
    assert(t.native() != t2.native()); // fresh context; no cross-translation state
    auto bad = r.compile("mini", "999");
    assert(!bad.ok() && bad.diagnostics().has_errors() && bad.diagnostics().at(0).code == "mini.range");

    options syntax_only; syntax_only.semantic = false;
    auto p = r.compile("mini","999","syntax.mini",syntax_only);
    assert(p.ok() && p.semantic_status() == SH_SEMANTIC_NOT_RUN);

    // Registry destruction cannot invalidate registered repair callback user data.
    auto rejected = make_registry().compile("mini", "oops", "bad.mini");
    assert(!rejected.ok() && rejected.diagnostics().has_errors());
    auto repairs = rejected.repairs().generate(0);
    assert(!repairs.candidates.empty());
    bool found = false;
    for (const auto& candidate : repairs.candidates)
        if (candidate.id == "mini-digits" || candidate.provider == "mini.replace") {
            assert(!candidate.edits.empty());
            assert(candidate.edits[0].replacement == "42");
            found = true;
        }
    assert(found);

    r.add_service({"mini.reader",role::reader,{}, {}, [](std::string_view s, std::string_view) {
        if (s.starts_with("read ")) return std::string(s.substr(5));
        return std::string(s);
    }});
    r.add_service({"mini.macro",role::token_macro,{}, {}, [](std::string_view s, std::string_view) {
        return s == "answer" ? std::string("42") : std::string(s);
    }});
    profile macro; macro.name="mini.macro-profile"; macro.base="mini";
    macro.services[role::reader] = "mini.reader";
    macro.extensions = {"mini.macro"};
    r.add_profile(std::move(macro));
    auto changed = r.compile("mini.macro-profile", "read answer", "/sample/file.mini");
    assert(changed.ok());
    assert(!changed.input_is_original() && changed.original_source() == "read answer");
    assert(changed.prepared_input() == "42");
    assert(changed.effective_filename() == "/sample/<shiba:mini.macro-profile:prepared>");
    assert(changed.tree().get(changed.tree().find("mini.literal")[0]).text == "42");

    r.add_service({"mini.prepare",role::preprocessor,{}, {}, [](std::string_view s, std::string_view) {
        return s == "magic" ? std::string("7") : std::string(s);
    }});
    profile custom; custom.name="mini.prepared"; custom.base="mini";
    custom.preprocess=preprocessing::custom;
    custom.services[role::preprocessor]="mini.prepare";
    r.add_profile(std::move(custom));
    auto prepped = r.compile("mini.prepared", "magic");
    assert(prepped.ok() && prepped.input_is_original()); // native input still original
    assert(prepped.prepared_input() == "magic" && prepped.tree().source() == "7");
    auto raw = r.compile("mini.prepared", "magic", "<input>",
                         [] { options o; o.no_preprocess=true; return o; }());
    assert(!raw.ok());

    // Low-level preparers can retain exact copied-source mappings rather than
    // claiming a physical position for arbitrary generated bytes.
    r.add_service({"mini.mapped", role::preprocessor, {}, [](sh_context* c) {
        return sh_register(c, SH_PREPARE, "mini.mapped", [](sh_context* c,
                const sh_request* req, void*) -> int {
            std::string_view input(static_cast<const char*>(req->data), req->size);
            if (!input.starts_with("prefix ")) return sh_fail(c, "missing prefix");
            auto tail = input.substr(7);
            if (!tail.empty() && !sh_prepare_map(c, 0, tail.size(), 7)) return 0;
            return req->write(req->writer, tail.data(), tail.size());
        }, nullptr) && sh_set_preparer(c, "mini.mapped");
    }});
    profile mapped; mapped.name="mini.mapped-profile"; mapped.base="mini.prepared";
    mapped.services[role::preprocessor]="mini.mapped";
    r.add_profile(std::move(mapped));
    auto located = r.compile("mini.mapped-profile", "prefix 999", "mapped.mini");
    assert(!located.ok());
    auto report = located.diagnostics().at(0);
    assert(report.code=="mini.range" && report.file=="mapped.mini" && report.span);
    assert(report.span->first == 7 && report.span->second == 10);

    r.add_service({"mini.bad-map", role::preprocessor, {}, [](sh_context* c) {
        return sh_register(c, SH_PREPARE, "mini.bad-map", [](sh_context* c,
                const sh_request* req, void*) -> int {
            return sh_prepare_map(c, 0, 3, 0) && req->write(req->writer, "999", 3);
        }, nullptr) && sh_set_preparer(c, "mini.bad-map");
    }});
    profile invalid; invalid.name="mini.bad-map-profile"; invalid.base="mini.prepared";
    invalid.services[role::preprocessor]="mini.bad-map";
    r.add_profile(std::move(invalid));
    auto unmapped = r.compile("mini.bad-map-profile", "123");
    assert(!unmapped.ok() && unmapped.error().find("mapping") != std::string::npos);

    r.add_service({"mini.unselected",role::preprocessor,{},[](sh_context*) { return 1; }});
    profile unselected; unselected.name="mini.unselected-profile"; unselected.base="mini.prepared";
    unselected.services[role::preprocessor]="mini.unselected";
    r.add_profile(std::move(unselected));
    auto forgotten = r.compile("mini.unselected-profile", "42");
    assert(!forgotten.ok() && forgotten.error().find("did not select") != std::string::npos);
}

void bad_profiles() {
    auto r = core_registry();
    throws([&]{ r.compile("ShibaCore", ""); }, "abstract");
    profile x; x.name="missing"; x.base="not-found";
    r.add_profile(x); throws([&]{ r.resolve("missing"); }, "unknown profile");
    profile a; a.name="a"; a.base="b";
    profile b; b.name="b"; b.base="a";
    r.add_profile(a); r.add_profile(b);
    throws([&]{r.resolve("a");}, "cycle");
    profile no; no.name="no-parser"; no.base="ShibaCore";
    r.add_profile(no); throws([&]{ r.resolve(no.name); }, "no parser");
    profile wrong; wrong.name="wrong"; wrong.base="c23";
    wrong.services[role::parser]="core.repair";
    r.add_profile(wrong); throws([&]{r.resolve(wrong.name);}, "incompatible");
    auto install=[](sh_context*) { return 1; };
    r.add_service({"forgot.parser",role::parser,{},install});
    profile forgot; forgot.name="forgot"; forgot.base="ShibaCore";
    forgot.services[role::parser]="forgot.parser";r.add_profile(forgot);
    auto t = r.compile("forgot", "int valid_c23;");
    assert(!t.ok() && t.error().find("did not select") != std::string::npos);
    auto independent = make_registry();
    profile syntax; syntax.name="syntax"; syntax.base="mini";
    syntax.services[role::semantic]=""; independent.add_profile(syntax);
    assert(independent.compile("syntax", "42").ok());
    options checking; checking.semantic=true;
    auto no_model = independent.compile("syntax", "42", "syntax.mini", checking);
    assert(!no_model.ok() && no_model.error().find("semantic model") != std::string::npos);
    r.add_service({"other.parser",role::parser,{},install});
    profile conflict; conflict.name="conflict"; conflict.base="c23";
    conflict.services[role::parser]="other.parser";
    r.add_profile(conflict); throws([&]{r.resolve(conflict.name);}, "conflicts");
    r.add_service({"cycle.one",role::extension,{"cycle.two"},install});
    r.add_service({"cycle.two",role::extension,{"cycle.one"},install});
    profile cs; cs.name="service-cycle"; cs.base="c23"; cs.extensions={"cycle.one"};
    r.add_profile(cs); throws([&]{r.resolve(cs.name);},"dependency cycle");
    profile dp;dp.name="dropped";dp.base="c23";dp.services[role::semantic]="";
    r.add_profile(dp); throws([&]{r.resolve(dp.name);},"disabled slot");
}
}
int main() {
    c23(); derivation(); bad_profiles();
    std::cout << "frontend core profiles, dependencies, semantic/repair lifetime and source policies passed\n";
}
