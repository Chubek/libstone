#include <shiba30/firestone_front.hpp>
#include <shiba30_diag.h>
#include <iostream>
#define CHECK(x) do{if(!(x))throw std::runtime_error("bridge check: " #x);}while(false)
int main(){
    using namespace shiba30;
    namespace b=firestone_front;
    try{
        session s;
        s.semantics();
        auto t=s.parse("int f(void){return 1;}","example.c");
        auto tree=b::adapt(t);
        CHECK(tree.root.kind==t.get(t.root()).kind);
        CHECK(tree.root.tags.at("shiba30.id")==std::to_string(t.root()));
        const auto number=t.find("number").at(0);
        CHECK(tree.spans.at(number).begin==t.get(number).begin);
        auto ambiguous=tree;
        ambiguous.spans.emplace(SH_NONE-1,tree.spans.at(number));
        CHECK(b::origin(ambiguous,tree.spans.at(number))==SH_NONE);
        auto wrong_file=tree.spans.at(number);
        wrong_file.file="other";
        CHECK(b::origin(tree,wrong_file)==SH_NONE);
        bool limited=false;
        try { auto limits=b::front::Limits{}; limits.nodes=1; (void)b::adapt(t,"<prepared>",limits); }
        catch(const std::length_error&) { limited=true; }
        CHECK(limited);
        session other;
        auto foreign=other.parse("int f(void){return 1;}","example.c");
        bool rejected=false;
        try { (void)b::emit(foreign,tree,{}); } catch(const error&) { rejected=true; }
        CHECK(rejected);
        b::front::Contract contract;
        t.walk([&](sh_id,const node& n,size_t){contract[n.kind]={};});
        CHECK(b::verify(tree,contract).empty());
        auto shape=b::project_scalar(t,number);
        CHECK(shape&&shape->shape.scalar.kind==::firestone::ir::TypeKind::Integer);
        auto u=b::unify_shape(b::type::Type::variable("T"),*shape);
        CHECK(u&&u->at("T")==shape->shape);
        auto solution=b::solve(tree,{{number,{"?a"},{"Int"}},{number,{"?a"},{"Bool"}}});
        CHECK(!solution.errors.empty());
        contract["number"]={0,0,false,[](const b::front::Node& n){return n.text=="2"?"":"extension expects 2";}};
        s.register_semantic_rule("front-contract",[contract](translation t){return b::verify_rule(t,contract);});
        CHECK(!sh_semantic_analyze(s.native()));
        CHECK(sh_diag_has_errors(s.native()));
        bool found=false;
        for(size_t i=0;i<sh_diag_count(s.native());++i){
            sh_diag_record r{};
            if(sh_diag_at(s.native(),i,&r)&&std::string(r.code)=="shiba.extension.firestone.contract")found=true;
        }
        CHECK(found);
        rejected=false;
        try { (void)b::emit(t,tree,{}); } catch(const error&) { rejected=true; }
        CHECK(rejected); // registering the rule invalidated the old snapshot

        session projected;
        sh_semantic_target unsigned_char{8,16,32,64,64,64,0};
        CHECK(sh_semantic_set_target(projected.native(),&unsigned_char));
        projected.register_semantic_model("shapes",[](translation t){
            const char* names[]={"const char","signed char","unsigned char","int","int"};
            auto ids=t.find("number");
            for(size_t i=0;i<ids.size();++i){
                sh_semantic_type fact{names[i],i==3?1u:0u,i==2, i==0, i==4, 3};
                CHECK(sh_semantic_publish_type(t.native(),ids[i],&fact));
            }
            return SH_SEMANTIC_CHECKED;
        }).set_semantic_model("shapes");
        auto pt=projected.parse("int f(void){return 1+2+3+4+5;}");
        auto ids=pt.find("number");
        CHECK(ids.size()==5);
        auto plain=b::project_scalar(pt,ids[0]);
        auto signed_char=b::project_scalar(pt,ids[1]);
        auto explicit_unsigned=b::project_scalar(pt,ids[2]);
        CHECK(plain&&plain->is_unsigned&&plain->read_only);
        CHECK(signed_char&&!signed_char->is_unsigned);
        CHECK(explicit_unsigned&&explicit_unsigned->is_unsigned);
        CHECK(!b::project_scalar(pt,ids[3])&&!b::project_scalar(pt,ids[4]));
        std::cout<<"Shiba30 Firestone frontend bridge passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
