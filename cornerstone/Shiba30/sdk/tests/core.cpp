#include <shiba30/sdk.hpp>
#include <shiba30/semantic.hpp>
#include <iostream>

using namespace shiba30;
static void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class F> void rejects(F f, string_view contains = {}) {
    try { f(); }
    catch (const error& e) {
        if (string_view(e.what()).find(contains) == string_view::npos) throw;
        return;
    }
    throw std::runtime_error("expected rejection");
}
int main() try {
    symbol_table symbols;
    symbols.define("x", 1);
    expect(symbols.reference("x", 3) == 1, "symbol lookup");
    symbols.bind_resolved(3, 1);
    expect(symbols.references_to(1) == std::vector<sh_id>{3}, "duplicate reference");
    symbols.enter();
    symbols.define("x", 2);
    symbols.reference("x", 3);
    expect(symbols.references_to(1).empty() &&
           symbols.references_to(2) == std::vector<sh_id>{3}, "reference rebinding");
    symbols.define("y", 3);
    expect(symbols.references_to(2).empty() && symbols.declaration_of(3) == 3,
           "declaration rebinding");
    symbols.reference("x", 4);
    expect(symbols.reference("missing", 4) == SH_NONE &&
           symbols.declaration_of(4) == SH_NONE && symbols.references_to(2).empty(),
           "unresolved rebinding");
    symbols.leave();

    session semantics;
    auto unit = semantics.parse("int f(void){ int x=1; return x; }");
    semantic_model snapshot(unit);
    auto ref = unit.find("identifier").back();
    auto decl = snapshot.symbols().declaration_of(ref);
    expect(snapshot.status() == SH_SEMANTIC_CHECKED && decl != SH_NONE &&
           snapshot.type_of(ref).integral(), "semantic snapshot");
    expect(snapshot.references_to(decl) == std::vector<sh_id>{ref}, "semantic references");
    unit.rewrite(ref, "identifier", "missing");
    semantic_model invalid_snapshot(unit);
    expect(invalid_snapshot.status() == SH_SEMANTIC_INVALID &&
           !invalid_snapshot.diagnostics().empty(), "invalid semantic snapshot");
    expect(snapshot.syntax().get(ref).text == "x" &&
           snapshot.symbols().declaration_of(ref) == decl, "snapshot ownership");

    session s;
    s.syntax({SH_STATEMENT, "send", "Send = 'send' '@id' ',' '@string' ';';", "send", 10, 5})
     .contract("send", 5, 5)
     .child("send", 1, "identifier")
     .child("send", 2, "punctuator", ",");
    auto rules = s.rules();
    expect(rules.size() == 1 && rules[0].keyword == "send", "ATX metadata");
    auto t = s.parse("void f(void){\n send out, \"hello\";\n}", "a.c");
    auto ids = t.find("send");
    expect(ids.size() == 1 && t.count(SH_CST), "extension or CST missing");
    auto n = t.get(ids.front());
    expect(t.locate(n.begin).line == 2 && t.locate(n.begin).file == "a.c", "location");
    auto token = n.children.at(2);
    auto saved = t.get(token);
    t.rewrite(token, "punctuator", ";");
    rejects([&]{ s.validate(); }, "expected");
    t.replace(token, saved);
    s.validate();
    auto a = t.emit({"send", "out", ids[0]});
    auto b = t.emit({"exit", ""});
    t.connect(a, b, "next");
    expect(t.reachable(a, b) && !t.reachable(b, a), "reachability");
    expect(t.instructions().at(0).origin == ids.front() && t.edges().at(0).to == b, "IR");
    t.clear_ir();
    expect(t.edges().empty() && t.instructions().empty(), "clear IR");
    rejects([&]{ t.get(SH_NONE); });
    bool rethrown = false;
    try { t.walk([](auto, const auto&, auto){ throw std::logic_error("visitor"); }); }
    catch (const std::logic_error&) { rethrown = true; }
    expect(rethrown, "visitor exception lost");
    s.remove_rule(0);
    expect(s.rules().empty() && rules[0].label == "send", "rule copy");
    s.semantics();
    rejects([&]{ s.parse("int f(void) { break; }"); });
    s.parse("int f(void) { return 1; }");
    expect(saved.text == ",", "node snapshot");
    session ext;
    ext.syntax({SH_STATEMENT, "return_number", "R = 'ret' '@number' ';';", "ret"})
       .contract("return_number", 3, 3).semantics();
    ext.parse("int f(void) { return 1; }"); // unused ATX registration is fine
    rejects([&]{ ext.parse("int f(void) { ret 1; }"); }, "unlowered ATX node");
    rejects([&]{ ext.parse("int f(void) { ret 1; }"); }, "unlowered ATX node");
    expect(ext.current().root() == SH_NONE, "failed parse retains tree");
    session malformed;
    malformed.syntax({SH_STATEMENT, "return_number", "R = 'ret' '@number' ';';", "ret"})
             .semantics().desugar([](translation tree) {
                 for (auto id : tree.find("return_number")) tree.rewrite(id, "return", "");
             });
    rejects([&]{ malformed.parse("int f(void) { ret 42; }"); }, "unlowered ATX node");
    ext.desugar([](translation tree) {
        for (auto id : tree.find("return_number")) {
            auto n = tree.get(id);
            n.kind = "return";
            n.children = {n.children.at(1)};
            tree.replace(id, n);
        }
    });
    auto lowered = ext.parse("int f(void) { ret 42; }");
    expect(lowered.find("return_number").empty() && lowered.find("return").size() == 1,
           "desugaring failed");
    rejects([&]{ ext.parse("void f(void) { ret 42; }"); }, "void function cannot return");
    rejects([&]{ ext.parse("int f(void) { ret 42; break; }"); }, "break");
    ext.parse("int f(void) { ret 7; }"); // retry after failed semantic analysis
    ext.semantics(false);
    expect(ext.parse("int f(void) { ret 7; }").find("return_number").size() == 1,
           "syntax-only parse should preserve ATX nodes");
    session pp;
    pp.capture().preprocess_virtual("#warning from-sdk\n", {});
    expect(pp.take_stderr().find("from-sdk") != string::npos && pp.take_stderr().empty(), "capture");
    pp.hook(SH_DIRECTIVE, "answer", [](translation, request r) {
        return "int " + string(r.argument) + " = VALUE;";
    }).hook(SH_DIRECTIVE, "stop", [](translation, request) -> string {
        throw error("rejected directive");
    });
    resources files{{"defs.h", "#define VALUE 42\n"}};
    rejects([&]{ pp.preprocess_virtual("#include \"missing.h\"\n", files); });
    rejects([&]{ pp.preprocess_virtual("#stop\n", files); }, "rejected directive");
    auto prepared = pp.preprocess_virtual("#include \"defs.h\"\n#answer result\n", files);
    expect(prepared.find("42") != string::npos && prepared.find("result") != string::npos,
           "virtual header or directive failed");
    pp.parse(prepared);
    std::cout << "SDK core tests passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
