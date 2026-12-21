#include <shiba30/sdk.hpp>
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
