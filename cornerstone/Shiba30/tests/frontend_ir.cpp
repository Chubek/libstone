#include <shiba30/frontend_ir.hpp>
#include <shiba30/frontend.hpp>
#include <libfront/ASTDeserializer.hpp>

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace si=shiba30::frontend_ir;
namespace sf=firestone::front;
#define CHECK(x) do { if(!(x)) throw std::runtime_error("frontend IR check: " #x); } while(false)

template<class F> void reject(F&& f) {
    bool rejected=false;
    try { f(); } catch(const std::exception&) { rejected=true; }
    CHECK(rejected);
}

// Tiny test language independent of C lexical/type conventions: an infix
// product of one decimal digit each. The frontend emits its own AST and
// selects scalar bitvector semantics deliberately, not by inspecting C types.
static int parse_product(sh_context* ctx, const sh_request* r, void*) {
    const std::string_view text(static_cast<const char*>(r->data),r->size);
    if (text.size()!=3 || text[0]<'0' || text[0]>'9' || text[1]!='x' ||
        text[2]<'0' || text[2]>'9') return sh_fail(ctx,"expected dxD product");
    char a[2]{text[0],0},b[2]{text[2],0};
    for (auto tree : {SH_AST,SH_CST}) {
        sh_id ids[2]{};
        sh_node lhs{"digit",a,0,1,nullptr,0}, rhs{"digit",b,2,3,nullptr,0};
        ids[0]=sh_add(ctx,tree,&lhs);ids[1]=sh_add(ctx,tree,&rhs);
        if (ids[0]==SH_NONE || ids[1]==SH_NONE) return 0;
        sh_node root{"product","x",0,3,ids,2};
        const auto id=sh_add(ctx,tree,&root);
        if (id==SH_NONE || !sh_set_root(ctx,tree,id)) return 0;
    }
    return 1;
}
static sf::Contract product_contract() {
    sf::Contract c;
    c["digit"]={0,0,true,[](const sf::Node& n){
        return n.text.size()==1 && n.text[0]>='0' && n.text[0]<='9' ? "" : "invalid digit";
    }};
    c["product"]={2,2,true,[](const sf::Node& n){
        return n.text=="x" && n.children[0].kind=="digit" &&
               n.children[1].kind=="digit" ? "" : "expected product";
    }};
    return c;
}
static si::verified_module lower(const sh_context* c) {
    auto snapshot=si::export_ast(c,product_contract(),"product.prepared");
    const auto root=sh_root(c,SH_AST);
    sh_node n{},a{},b{};
    CHECK(sh_get(c,SH_AST,root,&n));
    CHECK(sh_get(c,SH_AST,n.children[0],&a));
    CHECK(sh_get(c,SH_AST,n.children[1],&b));
    si::dialect_registry registry;
    return si::export_mlvm(registry,{
        {"shiba.i64_const",{"%a"},{},{a.text},si::origin::from(n.children[0])},
        {"shiba.i64_const",{"%b"},{},{b.text},si::origin::from(n.children[1])},
        {"shiba.i64_mul_wrap",{"%result"},{"%a","%b"},{},si::origin::from(root)},
        {"shiba.ret_i64",{},{"%result"},{},si::origin::synthetic("frontend result")}
    },snapshot.source());
}

int main() {
    try {
        using holder=std::unique_ptr<sh_context,decltype(&sh_free)>;
        holder context(sh_new(),sh_free);
        CHECK(context);
        CHECK(sh_register(context.get(),SH_LANGUAGE,"product",parse_product,nullptr));
        CHECK(sh_set_language(context.get(),"product"));
        CHECK(sh_set_semantic_analysis(context.get(),0));
        si::graph_adapter adapter(lower);
        CHECK(adapter.install(context.get()));
        sh_options opt{};
        opt.target="graph";opt.format="json";opt.sink="memory";opt.no_preprocess=1;opt.no_scripts=1;
        if (!sh_compile(context.get(),"6x7",3,"sample.product",&opt)) throw std::runtime_error(sh_error(context.get()));
        CHECK(sh_instruction_count(context.get())==4);
        CHECK(sh_edge_count(context.get())==3);
        sh_instruction i{};
        CHECK(sh_instruction_at(context.get(),2,&i));
        CHECK(std::string(i.op)=="shiba.i64_mul_wrap");
        CHECK(std::string(i.text).find("effects=pure")!=std::string::npos);

        auto tree=si::export_ast(context.get(),product_contract(),"product.prepared");
        CHECK(tree.root().kind=="product");
        CHECK(tree.root().children[0].text=="6");
        CHECK(tree.root().children[1].span.begin==2);
        CHECK(tree.source().prepared()=="6x7");
        CHECK(tree.source().spans().size()==3);
        CHECK(tree.source().current(context.get()));
        // Actual LibFront LF1 round trip, preserving tags, kinds and spans.
        const auto serialized=tree.serialize();
        CHECK(serialized.starts_with("LF1:"));
        CHECK(sf::deserialize(serialized)==tree.root());
        reject([&]{(void)si::export_ast(context.get(),{});});
        reject([&]{auto lim=sf::Limits{};lim.nodes=1;(void)si::export_ast(context.get(),product_contract(),"<p>",lim);});
        reject([&]{(void)tree.source().resolve(si::origin::from(SH_NONE-1));});
        reject([&]{(void)tree.source().resolve({SH_NONE,{}});});

        auto m=lower(context.get());
        CHECK(m.operations().size()==4);
        CHECK(m.operations()[2].ir.operand_types==std::vector<std::string>({"i64","i64"}));
        CHECK(m.text().find("shiba.i64_mul_wrap(%a, %b)")!=std::string::npos);
        CHECK(m.operations()[0].source.span->begin==0);
        CHECK(m.operations()[1].source.span->begin==2);
        CHECK(m.operations()[2].source.span->logical_file=="sample.product");
        CHECK(!m.operations()[3].source.span);
        CHECK(m.operations()[3].source.source.reason=="frontend result");
        auto libir=si::export_firestone(m);
        CHECK(libir.graph.verify().empty());
        auto& instructions=libir.graph.cfg().block(libir.graph.cfg().entry()).instructions;
        CHECK(instructions.size()==4 && instructions[2].opcode==si::fir::Opcode::Mul);
        CHECK(instructions[2].annotation=="shiba.i64_mul_wrap");
        CHECK(libir.origins[0].span->end==1);
        CHECK(libir.effects[3]==std::vector<std::string>({"control"}));
        // Source is copied, not borrowed from native callback storage.
        CHECK(sh_compile(context.get(),"2x3",3,"changed.product",&opt));
        CHECK(!tree.source().current(context.get()));
        CHECK(m.source().prepared()=="6x7");
        reject([&]{si::publish_graph(context.get(),m);});
        CHECK(m.operations()[0].source.span->logical_file=="sample.product");

        // Custom operations carry an exact type/effect/literal contract in
        // the actual MLVM registry. They need no C or scalar semantics.
        si::dialect_registry registry;
        si::dialect_schema dialect{"demo",{
            {{"demo.const",{},{"demo.t"},0,0,{"pure"}},{si::literal_kind::unsigned64}},
            {{"demo.write",{"demo.t"},{},0,0,{"io"}},{}}
        }};
        registry.add(dialect);
        const auto synthetic=si::origin::synthetic("test constant");
        const auto current=si::export_ast(context.get(),product_contract()).source();
        auto custom=si::export_mlvm(registry,{
            {"demo.const",{"%v"},{},{"18446744073709551615"},synthetic},
            {"demo.write",{},{"%v"},{},synthetic}
        },current);
        CHECK(custom.operations()[0].ir.result_types[0]=="demo.t");
        CHECK(custom.operations()[1].effects==std::vector<std::string>({"io"}));
        reject([&]{(void)si::export_firestone(custom);});
        reject([&]{registry.add(dialect);});
        reject([&]{registry.add({"bad",{{{"bad.op",{}, {},0,0,{"pure","io"}},{}}}});});
        reject([&]{registry.add({"region",{{{"region.op",{},{},1,0,{"pure"}},{}}}});});
        reject([&]{registry.add({"empty",{{{"empty.op",{}, {},0,0,{}},{}}}});});
        reject([&]{(void)si::export_mlvm(registry,{
            {"demo.const",{"%v"},{},{"-1"},synthetic}},current);});
        reject([&]{(void)si::export_mlvm(registry,{
            {"demo.const",{"%v"},{},{"18446744073709551616"},synthetic}},current);});
        reject([&]{(void)si::export_mlvm(registry,{
            {"demo.const",{"%v"},{},{"1]; demo.write(%x)"},synthetic}},current);});
        reject([&]{(void)si::export_mlvm(registry,{
            {"demo.write",{},{"%missing"},{},synthetic}},current);});
        reject([&]{(void)si::export_mlvm(registry,{
            {"shiba.i64_const",{"%v"},{},{"0"},synthetic},
            {"demo.write",{},{"%v"},{},synthetic}},current);});
        reject([&]{(void)si::export_mlvm(registry,{
            {"demo.const",{"%v"},{},{"1"},synthetic},
            {"demo.const",{"%v"},{},{"2"},synthetic}},current);});
        reject([&]{(void)si::export_mlvm(registry,{
            {"missing.op",{},{},{},synthetic}},current);});
        reject([&]{ (void)si::verify_mlvm_text(registry,
            "module { %v = demo.const() [1] : () -> (i64); }", current,{synthetic}); });
        reject([&]{ (void)si::verify_mlvm_text(registry,custom.text(),current,{synthetic}); });

        // Eager scalar dialect operations preserve trap effects in the IR,
        // even when an instruction result is unused. There is no evaluator.
        auto trap=si::export_mlvm(registry,{
            {"shiba.i64_const",{"%a"},{},{"-9223372036854775808"},synthetic},
            {"shiba.i64_const",{"%b"},{},{"0"},synthetic},
            {"shiba.i64_sdiv_trap",{"%unused"},{"%a","%b"},{},synthetic},
            {"shiba.i64_eq",{"%eq"},{"%a","%b"},{},synthetic},
            {"shiba.ret_i1",{},{"%eq"},{},synthetic}
        },current);
        CHECK(trap.operations()[2].effects[0]=="may_trap");
        auto fir=si::export_firestone(trap);
        CHECK(fir.graph.verify().empty());
        CHECK(fir.graph.cfg().block(fir.graph.cfg().entry()).instructions.size()==5);
        CHECK(fir.effects[2][0]=="may_trap");
        CHECK(fir.graph.type(3)==si::fir::Type::boolean());

        // Returns must terminate a scalar module, not silently lose later ops.
        auto unended=si::export_mlvm(registry,{
            {"shiba.i64_const",{"%a"},{},{"1"},synthetic}
        },current);
        reject([&]{(void)si::export_firestone(unended);});
        auto after_return=si::export_mlvm(registry,{
            {"shiba.i64_const",{"%a"},{},{"1"},synthetic},
            {"shiba.ret_i64",{},{"%a"},{},synthetic},
            {"shiba.i64_const",{"%b"},{},{"2"},synthetic}
        },current);
        reject([&]{(void)si::export_firestone(after_return);});

        // The same adapter is a composable service in the language-profile SDK.
        namespace sfp=shiba30::frontend;
        auto profiles=sfp::core_registry();
        profiles.add_service({"product.parser",sfp::role::parser,{},[](sh_context* c){
            return sh_register(c,SH_LANGUAGE,"product",parse_product,nullptr) &&
                   sh_set_language(c,"product");
        }});
        sfp::service adapter_service{"product.mlvm",sfp::role::lowering,{"product.parser"}};
        adapter_service.install_scoped=[](sh_context* c,sfp::lifetime& owner){
            return owner.make<si::graph_adapter>(lower)->install(c);
        };
        profiles.add_service(std::move(adapter_service));
        sfp::profile product;
        product.name="product"; product.base="ShibaCore";
        product.services={{sfp::role::parser,"product.parser"},{sfp::role::lowering,"product.mlvm"}};
        product.semantic_default=false;
        profiles.add_profile(std::move(product));
        profiles.validate();
        sfp::options graph; graph.target="graph";
        auto result=profiles.compile("product","3x4","profile.product",graph);
        if (!result) throw std::runtime_error(result.error());
        CHECK(sh_instruction_count(result.native())==4);
        CHECK(sh_edge_count(result.native())==3);
        auto profile_tree=si::export_ast(result.native(),product_contract());
        CHECK(profile_tree.source().prepared()=="3x4");
        CHECK(!profiles.compile("product","invalid","bad.product",graph));

        std::cout<<"Shiba30 verified frontend IR adapters passed\n";
        return 0;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
