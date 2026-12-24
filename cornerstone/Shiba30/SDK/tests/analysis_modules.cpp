#include <cassert>
#include <nlohmann/json.hpp>
#include <shiba30/alias.hpp>
#include <shiba30/compilation_database.hpp>
#include <shiba30/datalayout.hpp>
#include <shiba30/incremental.hpp>
#include <shiba30/lowering.hpp>
#include <shiba30/pass_manager.hpp>
using namespace shiba30;
template <class F> void rejects(F f) {
    try {
        f();
    } catch (const error &) {
        return;
    }
    throw error("expected rejection");
}
void modules() {
    c_type i{scalar_kind::integer}, ch{scalar_kind::character}, lng{scalar_kind::long_};
    data_layout win({data_model::llp64}), linux64, small({data_model::ilp32});
    assert(win.of(lng).size == 4 && linux64.of(lng).size == 8);
    assert(small.of(i.address()).size == 4 && win.of(i.address()).size == 8);
    auto a = i;
    a.extent = 3;
    auto rec = linux64.record({ch, a, ch});
    assert(rec.offsets == std::vector<size_t>({0, 4, 16}) && rec.size == 20);
    assert(win.record({ch, a}, true).size == 12);
    a.extent = SIZE_MAX;
    rejects([&] { win.of(a); });
    incremental_project project;
    project.update("a", "ab\ncd");
    project.update("b", "hdr");
    project.dependencies("a", {"b"});
    project.dependencies("b", {"a"});
    diagnostic d{severity::warning, "W", "msg", {"a", 3, 4}, {{{"a", 3, 4}, "X"}}};
    assert(d.format(project.sources()) == "a:2:1: warning [W] msg");
    project.patch("a", d.fixes);
    assert(project.sources().source("a") == "ab\nXd");
    rejects([&] { project.patch("a", {d.fixes[0], d.fixes[0]}); });
    project.rebuild("a", [](auto &, auto &) {});
    project.update("b", "new");
    assert(project.pending().contains("a"));
    rejects([&] { project.rebuild("a", [](auto &, auto &) { throw error("failed"); }); });
    assert(project.pending().contains("a"));
    auto db = compilation_database::from_json(nlohmann::json::parse(
        R"([{"directory":"/src","file":"a.c","arguments":["cc","a.c"]},{"directory":"/src","file":"./a.c","command":"cc -g a.c"}])"));
    assert(db.lookup("/src/a.c").size() == 2);
    analysis_manager cache;
    pass_manager<int> passes;
    int unit = 5, calls = 0;
    auto twice = [&] {
        return cache.get<int>("twice", [&] {
            ++calls;
            return unit * 2;
        });
    };
    assert(twice() == 10 && twice() == 10 && calls == 1);
    passes.add("inc", [](int &u, analysis_manager &) {
        ++u;
        return true;
    });
    auto changed = passes.run(unit, cache);
    assert(changed.size() == 1 && twice() == 12 && calls == 2);
    points_to pt;
    pt.address(1, 11);
    pt.address(2, 22);
    pt.copy(3, 1);
    pt.copy(4, 3);
    pt.copy(3, 4);
    pt.solve();
    assert(alias(pt, 1, 2) == alias_result::no && alias(pt, 1, 4) == alias_result::must);
    pt.copy(3, 2);
    pt.solve();
    assert(alias(pt, 1, 4) == alias_result::may);
    pt.copy(2, 99);
    pt.solve();
    assert(pt.incomplete(2));
    pt.escape(1);
    pt.solve();
    assert(pt.incomplete(4));
}
template <class Parse> void frontend(Parse parse) {
    auto m = parse("int f(int x){int y=0;if(x)y=1;else y=2;return y;} int g(void){return 1;}");
    assert(m.functions().size() == 2 && m.diagnostics().empty());
    auto id = m.functions().front();
    auto &t = m.syntax();
    auto p = t.get(t.child(t.child(id, "declarator"), "parameters")).children.at(0);
    assert(m.references_to(p).size() == 1 && m.type_of(p).integral());
    auto loop =
        parse("int h(int x){for(int "
              "i=0;i<3;i++){if(i==1)continue;x=x+i;}while(x){x--;if(x==2)break;}return x;}");
    auto f = lower(m, id);
    verify(lower(m, m.functions().back()));
    auto phi = std::find_if(f.values.begin(), f.values.end(),
                            [](auto &v) { return v.incoming.size() == 2; });
    assert(phi != f.values.end());
    phi->incoming.erase(phi->incoming.begin());
    rejects([&] { verify(f); });
    auto h = lower(loop, loop.functions()[0]);
    verify(h);
    h.cfg.blocks[h.cfg.entry].successors[0] = SH_NONE;
    rejects([&] { verify(h); });
    auto shadow = parse("int f(int x){ { int x=5; x++; } return x; }");
    auto fn = shadow.functions()[0];
    auto &st = shadow.syntax();
    auto param = st.get(st.child(st.child(fn, "declarator"), "parameters")).children.at(0);
    assert(shadow.references_to(param).size() == 1);
    auto missing = parse("int f(void){return missing;}");
    assert(missing.diagnostics().size() == 1);
    auto global = parse("int x;int f(void){x=1;return x;}");
    rejects([&] { lower(global, global.functions()[0]); });
    auto storage = parse("int f(void){static int x=1;return x;}");
    rejects([&] { lower(storage, storage.functions()[0]); });
    auto unsupported = parse("int f(int x){return x&&1;}");
    rejects([&] { lower(unsupported, unsupported.functions()[0]); });
}
int main() {
    modules();
    session s;
    frontend([&](string_view code) { return semantic_model(s.parse(code)); });
}
