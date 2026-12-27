#include <shiba30/semantic_database.hpp>
#include <shiba30_diag.h>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
using namespace shiba30::semantics;
#define TEST(x) do { if (!(x)) throw std::runtime_error(std::string("semantic_database line ")+std::to_string(__LINE__)+": " #x); } while(false)

static int parser(sh_context* ctx,const sh_request* req,void*) {
    std::string source(static_cast<const char*>(req->data),req->size);
    auto space=source.find(' ');
    if (space==std::string::npos) return sh_fail(ctx,"expected name and number");
    auto add=[&](const char* kind,const std::string& value,size_t begin,size_t end) {
        sh_node n{kind,value.c_str(),begin,end,nullptr,0};
        return sh_add(ctx,SH_AST,&n);
    };
    sh_id children[]={
        add("mini.name",source.substr(0,space),0,space),
        add("mini.literal",source.substr(space+1),space+1,source.size()),
        add("mini.decl","add",0,space),
        add("mini.decl","add",0,space),
        add("mini.decl","shadow",0,space)
    };
    for(auto id:children) if(id==SH_NONE) return 0;
    sh_node root{"mini.program","",0,source.size(),children,5};
    auto id=sh_add(ctx,SH_AST,&root);
    return id!=SH_NONE && sh_set_root(ctx,SH_AST,id);
}
static bool compile(sh_context* ctx,const char* source) {
    sh_options o{};o.target="ast";o.format="json";o.sink="memory";o.no_preprocess=1;
    return sh_compile(ctx,source,std::strlen(source),"mini", &o)==1;
}
static std::unique_ptr<sh_context,decltype(&sh_free)> fresh() {
    std::unique_ptr<sh_context,decltype(&sh_free)> c(sh_new(),sh_free);
    TEST(c && sh_register(c.get(),SH_LANGUAGE,"mini",parser,nullptr) && sh_set_language(c.get(),"mini"));
    return c;
}
template<class F> void rejected(F&& f) {
    bool found=false; try{f();}catch(const std::invalid_argument&){found=true;}
    TEST(found);
}
static type_descriptor scalar(const std::string& spelling,unsigned bits,
                              cc::Signedness sign=cc::Signedness::signed_integer) {
    return {"scalar",spelling,{}, {},fs::type::Type::atomic(fs::ir::Type::integer(bits)),
        cc::IntegerSemantics{bits,sign,cc::OverflowMode::trapping,cc::ExceptionalMode::trapping},true};
}
int main() try {
    model frontend("mini.semantic");
    // Install dependent stages out of order; the model resolves dependencies
    // and executes each exactly once in a fresh database.
    frontend.add_stage({"check",{"bind"},[](database& db) {
        const auto& nodes=db.node(db.root()).children;
        auto number=nodes[1];
        auto type=db.type_of(number).value();
        auto value=cc::BigInt(db.node(number).text);
        auto obligation=db.require(number,"mini.integer-domain","literal outside signed eight-bit domain");
        if (!db.type(type).descriptor.integer->fits(value)) {
            db.discharge(obligation,{verdict::violated,"literal not representable"});
        } else {
            db.discharge(obligation,{verdict::satisfied,"literal representable"});
            auto operation=db.evaluate_integer(type,cc::IntOp::add,value,cc::BigInt(1));
            db.discharge(db.require(number,"mini.integer-add","addition is exceptional"),
                         db.integer_evidence(operation));
        }
        db.assign_effects(number,{"read"});
        db.discharge(db.require(number,"mini.effect","invalid effect"),db.effect_evidence(number,{"read","io"}));
        db.assign_ownership(number,ownership::borrowed);
        db.discharge(db.require(number,"mini.ownership","invalid ownership"),db.ownership_evidence(number,{ownership::borrowed}));
        return evidence{verdict::satisfied,"checked all required operations"};
    }});
    frontend.add_stage({"bind",{"types"},[](database& db) {
        auto& children=db.node(db.root()).children;
        auto global=db.root_scope(), local=db.new_scope(global);
        auto i8=db.intern(scalar("i8",8)), i16=db.intern(scalar("i16",16));
        auto first=db.declare(global,{"value","add",i8,children[2],false,callable{{i8},false}});
        auto second=db.declare(global,{"value","add",i16,children[3],false,callable{{i16},false}});
        TEST(first!=second);
        TEST(db.lookup(local,"value","add").size()==2);
        // Both overload ambiguity and lexical hiding are explicit.
        rejected([&]{ db.declare(global,{"value","add",i8,children[4],false,callable{{i8},false}}); });
        auto ov=db.resolve_overload(local,"value","add",{i8});
        TEST(ov.status==overload_status::unique && ov.selected==first);
        auto wider=db.resolve_overload(local,"value","add",{i16});
        TEST(wider.selected==second);
        auto left=db.declare(global,{"value","mix",i8,children[2],false,callable{{i8,i16},false}});
        auto right=db.declare(global,{"value","mix",i16,children[3],false,callable{{i16,i8},false}});
        auto ambiguous=db.resolve_overload(local,"value","mix",{i8,i8});
        TEST(ambiguous.status==overload_status::ambiguous && !ambiguous.selected &&
             ambiguous.best==std::vector<symbol_id>({left,right}));
        auto shadow=db.declare(local,{"value","add",i8,children[4]});
        TEST(db.lookup(local,"value","add")==std::vector<symbol_id>{shadow});
        TEST(db.lookup(local,"type","add").empty());
        auto ref=children[0], number=children[1];
        db.assign_type(number,i8); db.assign_type(ref,i8);
        db.set_scope(ref,local); db.bind(ref,shadow); db.expose_visible(ref,local,"value");
        TEST(db.binding(ref)==shadow && db.scope_of(ref)==local);
        rejected([&]{ db.assign_type(ref,i16); });
        rejected([&]{ db.assign_type(SH_NONE,i8); });
        auto box=db.intern({"box","Box<i8>",{i8},{{"ownership","owned"}}});
        TEST(db.type(box).descriptor.arguments==std::vector<type_id>{i8});
        db.add_conversion(box,i8,2,true);
        TEST(!db.conversion(box,i8) && db.conversion(box,i8,true)==2u);
        TEST(db.conversion(i8,i16)==1u && !db.conversion(i16,i8));
        auto nominal=db.intern(scalar("AnotherI8",8));
        TEST(nominal!=i8 && !db.conversion(nominal,i8));
        TEST(db.type(i8).structural_id==db.type(nominal).structural_id);
        auto generic=db.intern({"box","T",{i8},{},fs::type::Type::variable("T")});
        auto sol=db.unify_shapes(generic,i8);
        TEST(sol.conclusion.result==verdict::satisfied && sol.substitution &&
             sol.substitution->at("T")==fs::type::Type::atomic(fs::ir::Type::integer(8)));
        TEST(db.unify_shapes(box,i8).conclusion.result==verdict::unknown);
        rejected([&]{ db.intern({"box","bad box",{}, {}}); });
        return evidence{verdict::satisfied,"lexical binding complete"};
    }});
    frontend.add_stage({"types",{},[](database& db) {
        db.register_constructor({"scalar",0,0});
        db.register_constructor({"box",1,1});
        rejected([&]{db.intern({"unknown","?",{}});});
        auto a=db.intern(scalar("i8",8)), b=db.intern(scalar("i16",16));
        TEST(a!=b && db.intern(scalar("i8",8))==a);
        TEST(db.type_universe().size()==2);
        return evidence{verdict::satisfied,"type constructors declared"};
    }});
    auto context=fresh();
    TEST(frontend.install(context.get()));
    TEST(compile(context.get(),"x 12"));
    TEST(sh_semantic_status(context.get())==SH_SEMANTIC_CHECKED);
    auto db=frontend.last_result(context.get());
    TEST(db && db->stages().size()==3 && db->stages()[0].name=="types" &&
         db->stages()[1].name=="bind" && db->stages()[2].name=="check");
    auto children=db->node(db->root()).children;
    sh_semantic_type published{};
    TEST(sh_semantic_type_at(context.get(),children[1],&published) &&
         std::string(published.spelling)=="i8");
    TEST(sh_semantic_declaration(context.get(),children[0])==children[4]);
    TEST(sh_semantic_visible_count(context.get(),children[0])==2 &&
         std::string(sh_semantic_visible_at(context.get(),children[0],0))=="add");
    TEST(!compile(context.get(),"x 127")); // arithmetic overflows signed i8
    TEST(sh_semantic_status(context.get())==SH_SEMANTIC_INVALID && sh_diag_count(context.get()));
    TEST(frontend.last_result(context.get()) && frontend.last_result(context.get())->status()==SH_SEMANTIC_INVALID);
    TEST(!compile(context.get(),"x 200")); // literal itself is outside signed i8
    TEST(sh_semantic_status(context.get())==SH_SEMANTIC_INVALID);
    TEST(compile(context.get(),"x 2")); // new translation, no old evidence
    TEST(sh_semantic_status(context.get())==SH_SEMANTIC_CHECKED);
    sh_semantic_target profile{8,16,16,32,64,32,1};
    TEST(sh_semantic_set_target(context.get(),&profile));
    TEST(!frontend.last_result(context.get())); // stale revision

    model incomplete("mini.incomplete");
    bool executed=false;
    incomplete.add_stage({"unverified",{},[](database& db){
        db.require(db.root(),"mini.pending","pending constraint");
        return evidence{verdict::unknown,"insufficient facts"};
    }});
    incomplete.add_stage({"dependent",{"unverified"},[&](database&){
        executed=true;return evidence{verdict::satisfied,"unexpected"};
    }});
    auto other=fresh();
    TEST(incomplete.install(other.get()) && compile(other.get(),"x 0"));
    TEST(sh_semantic_status(other.get())==SH_SEMANTIC_INCOMPLETE && !executed);
    TEST(incomplete.last_result(other.get())->stages()[1].conclusion.result==verdict::unknown);
    model cycle("mini.cycle");
    cycle.add_stage({"a",{"b"},[](database&){return evidence{verdict::satisfied,"a"};}});
    cycle.add_stage({"b",{"a"},[](database&){return evidence{verdict::satisfied,"b"};}});
    auto third=fresh();
    rejected([&]{cycle.install(third.get());});

    limits bounded;
    bounded.visible_total=1;
    model visibility("mini.visibility",bounded);
    visibility.add_stage({"visibility",{},[](database& db) {
        db.register_constructor({"scalar",0,0});
        auto t=db.intern(scalar("i8",8));
        auto children=db.node(db.root()).children;
        auto scope=db.root_scope();
        db.declare(scope,{"value","only",t,children[2]});
        db.expose_visible(children[0],scope,"value");
        db.expose_visible(children[0],scope,"value"); // duplicate at capacity
        db.expose_visible(children[0],scope,"type");  // no matching names
        if (db.node(children[0]).text=="truncate") {
            db.declare(scope,{"value","another",t,children[3]});
            db.expose_visible(children[0],scope,"value");
        }
        return evidence{verdict::satisfied,"visibility collected"};
    }});
    auto fourth=fresh();
    TEST(visibility.install(fourth.get()) && compile(fourth.get(),"x 0"));
    TEST(sh_semantic_status(fourth.get())==SH_SEMANTIC_CHECKED);
    TEST(compile(fourth.get(),"truncate 0"));
    TEST(sh_semantic_status(fourth.get())==SH_SEMANTIC_INCOMPLETE);
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
