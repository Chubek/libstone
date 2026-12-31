#pragma once
#include <Algorithms/Synthesis/GeneralWire.hpp>
#include <Algorithms/EGraph/EGraph.hpp>
#define EQUINOXNG_DISABLE_DSLUTILS
#include <EquinoxNG.hpp>
#include <sexp.h>
#include <charconv>
#include <fstream>
#include <filesystem>
#include <mutex>
#include <sstream>

namespace archbe {
namespace p=Firestone::proof;
namespace g=henpeck::algorithms::synthesis::general;
namespace eq=equinoxng;
using p::require;
struct Node {
    std::string atom;
    std::vector<Node> children;
    bool list=false;
    bool operator==(const Node&)const=default;
};
inline std::string text(const Node& n){
    if(!n.list)return n.atom;
    std::string s="(";for(auto& x:n.children){if(s.size()>1)s+=" ";s+=text(x);}return s+")";
}
inline bool name(std::string_view s){
    if(s.empty()||s.size()>64)return false;
    for(char c:s)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'))return false;
    return !(s.front()>='0'&&s.front()<='9');
}
inline std::uint64_t number(std::string_view s){
    std::uint64_t n=0;auto r=std::from_chars(s.data(),s.data()+s.size(),n);
    require(!s.empty()&&r.ec==std::errc{}&&r.ptr==s.data()+s.size()&&std::to_string(n)==s,"invalid canonical unsigned numeral");return n;
}
inline bool numeral(std::string_view s){return !s.empty()&&s.front()>='0'&&s.front()<='9';}
inline Node parse(std::string_view source){
    // sfsexp's global pool is serialized, and the accepted DSL has one
    // ASCII list with no quoting, binary atoms, reader macros or comments.
    require(source.size()<=65536,"S-expression byte limit");int depth=0;bool closed=false;std::size_t count=0;
    for(char c:source){
        if(c==' '||c=='\t'||c=='\r'||c=='\n')continue;
        require(!closed,"trailing S-expression text");
        if(c=='('){require(++depth<=48,"S-expression depth limit");++count;}
        else if(c==')'){require(depth>0,"unbalanced expression");if(--depth==0)closed=true;}
        else require(depth>0&&((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='?'||c=='-'),"invalid S-expression atom");
    }
    require(closed&&depth==0&&count<=4096,"incomplete or oversized S-expression");
    static std::mutex lock;std::lock_guard guard(lock);
    struct Cleanup{void operator()(sexp_t* s)const{if(s)destroy_sexp(s);sexp_cleanup();}};
    std::string buf(source);std::unique_ptr<sexp_t,Cleanup> root(parse_sexp(buf.data(),buf.size()));
    require(root&&root->next==nullptr,"sfsexp parse error");
    std::size_t nodes=0;
    auto convert=[&](auto&& self,const sexp_t* x,unsigned level)->Node{
        require(x&&++nodes<=4096&&level<=48,"S-expression node/depth limit");
        if(x->ty==SEXP_VALUE){require(x->aty==SEXP_BASIC&&x->val,"expected basic atom");return {x->val,{},false};}
        require(x->ty==SEXP_LIST,"invalid sfsexp node");
        Node n{"",{},true};for(auto* child=x->list;child;child=child->next)n.children.push_back(self(self,child,level+1));return n;
    };return convert(convert,root.get(),0);
}
// Rewritten expressions can be bare input variables or word literals. Parse
// those through the same bounded sfsexp parser, without loosening request syntax.
inline Node parse_expression(std::string_view source){
    require(source.size()<=65536,"expression byte limit");
    if(!source.empty()&&source.front()=='(')return parse(source);
    auto wrapped=parse("("+std::string(source)+")");
    require(wrapped.list&&wrapped.children.size()==1&&!wrapped.children[0].list,"invalid atomic expression");
    return wrapped.children[0];
}
inline const std::string& atom(const Node& n){require(!n.list&&!n.atom.empty(),"expected atom");return n.atom;}
inline const std::vector<Node>& form(const Node& n,std::string_view tag,std::size_t min,std::size_t max){
    require(n.list&&n.children.size()>=min&&n.children.size()<=max&&!n.children[0].list&&n.children[0].atom==tag,"invalid BESynth form");return n.children;
}
struct Operator{const char* name;p::Op op;unsigned arity;};
inline constexpr Operator ops[]={{"add",p::Op::Add,2},{"sub",p::Op::Sub,2},{"mul",p::Op::Mul,2},{"and",p::Op::BvAnd,2},{"or",p::Op::BvOr,2},{"xor",p::Op::BvXor,2},{"not",p::Op::BvNot,1},{"shl",p::Op::BvShl,2},{"lshr",p::Op::BvLShr,2},{"neg",p::Op::Neg,1}};
inline Operator operation(std::string_view s){for(auto x:ops)if(x.name==s)return x;throw p::Error("unsupported operation: "+std::string(s));}
inline Operator operation(p::Op o){for(auto x:ops)if(x.op==o)return x;throw p::Error("unsupported HOL operation");}
using Env=std::map<std::string,p::Term>;
inline p::Term term(const Node& n,p::Type t,Env& env,bool patterns=false){
    if(!n.list){
        if(numeral(n.atom))return p::Term::number(p::Integer(std::to_string(number(n.atom))),t);
        if(patterns&&n.atom.starts_with("?")){auto s=n.atom.substr(1);require(name(s),"invalid pattern variable");auto [i,_]=env.emplace(n.atom,p::Term::free("pattern_"+s,t));return i->second;}
        auto i=env.find(n.atom);require(i!=env.end(),"undeclared expression variable");return i->second;
    }
    require(!n.children.empty(),"empty expression");auto o=operation(atom(n.children[0]));require(n.children.size()==o.arity+1,"operation arity");
    std::vector<p::Term> args;for(std::size_t i=1;i<n.children.size();++i)args.push_back(term(n.children[i],t,env,patterns));
    return p::Term::apply(o.op,args);
}
inline Node surface(const p::Term& t){
    if(t.op()==p::Op::Free||t.op()==p::Op::Number)return {t.symbol(),{},false};
    Node n{"",{{operation(t.op()).name,{},false}},true};
    for(auto& c:t.args())n.children.push_back(surface(c));
    return n;
}
struct Rule{bool proof;Node lhs,rhs;};
struct Request{
    unsigned width,height;std::vector<std::string> inputs;std::vector<std::uint64_t> constants;
    std::map<std::string,std::size_t> weights;Node goal;std::vector<Rule> rules;
    std::map<std::string,std::vector<std::uint64_t>> fixed_counts;
};
inline Request request(std::string_view source){
    auto node=parse(source);auto& f=form(node,"besynth",8,8);
    auto w=number(atom(f[1])),h=number(atom(f[2]));require(w>=1&&w<=64&&h>=1&&h<=3,"width/height outside synthesis profile");
    Request q{static_cast<unsigned>(w),static_cast<unsigned>(h),{},{},{},{},{},{}};
    std::set<std::string> seen;
    auto& inputs=form(f[3],"inputs",1,5);
    for(std::size_t i=1;i<inputs.size();++i){auto n=atom(inputs[i]);require(name(n)&&!n.starts_with("be_")&&seen.insert(n).second,"invalid/duplicate input");q.inputs.push_back(n);}
    auto& constants=form(f[4],"constants",1,5);
    for(std::size_t i=1;i<constants.size();++i){auto v=number(atom(constants[i]));require(w==64||v<(std::uint64_t{1}<<w),"constant out of range");require(std::find(q.constants.begin(),q.constants.end(),v)==q.constants.end(),"duplicate constant");q.constants.push_back(v);}
    // A three-field shift production fixes the second operand to a declared,
    // in-range word literal. It never substitutes a variable shift count.
    // Old two-field operator requests retain their original grammar exactly.
    auto& operators=form(f[5],"operators",1,19);
    for(std::size_t i=1;i<operators.size();++i){
        auto& row=operators[i];require(row.list&&(row.children.size()==2||row.children.size()==3),"invalid operator weight");
        auto n=atom(row.children[0]);operation(n);auto v=number(atom(row.children[1]));require(v>0&&v<=1000000,"invalid cost");
        if(row.children.size()==2){require(q.weights.emplace(n,v).second,"duplicate operator");continue;}
        require(n=="shl"||n=="lshr","only shifts support fixed counts");
        auto c=number(atom(row.children[2]));require(c<w&&std::find(q.constants.begin(),q.constants.end(),c)!=q.constants.end(),"fixed shift count must be an in-range grammar constant");
        auto [it,inserted]=q.weights.emplace(n,v);
        require(inserted||(q.fixed_counts.contains(n)&&it->second==v),"incompatible operator productions");
        auto& counts=q.fixed_counts[n];require(std::find(counts.begin(),counts.end(),c)==counts.end(),"duplicate fixed count");counts.push_back(c);
    }
    q.goal=form(f[6],"goal",2,2)[1];
    auto& rules=form(f[7],"rules",1,33);
    for(std::size_t i=1;i<rules.size();++i){auto& r=rules[i];require(r.list&&r.children.size()==3,"invalid rewrite rule");auto k=atom(r.children[0]);require(k=="proof"||k=="pattern","unknown rewrite kind");q.rules.push_back({k=="proof",r.children[1],r.children[2]});}
    return q;
}
struct Context{
    p::Type type;Env env;std::vector<p::Term> inputs;p::Term goal;
    g::Plan plan;g::Problem problem;g::Cost cost;
};
inline Context context(const Request& q){
    auto t=p::Type::bits(q.width);Env env;std::vector<p::Term> inputs;std::vector<g::Rule> rules;
    for(auto& n:q.inputs){auto v=p::Term::free(n,t);env.emplace(n,v);inputs.push_back(v);rules.push_back({v,{}});}
    for(auto n:q.constants)rules.push_back({p::Term::number(p::Integer(std::to_string(n)),t),{}});
    g::Cost cost;cost.default_weight=1;cost.weights[p::Op::Free]=0;cost.weights[p::Op::Number]=1;
    for(auto& [n,w]:q.weights){auto o=operation(n);cost.weights[o.op]=w;std::vector<p::Term> args;std::vector<g::Hole> holes;
        if(auto it=q.fixed_counts.find(n);it!=q.fixed_counts.end()){
            auto h=p::Term::free("be_h0",t);
            for(auto c:it->second){auto literal=p::Term::number(p::Integer(std::to_string(c)),t);rules.push_back({p::Term::apply(o.op,{h,literal}),{{h,"Word"}}});}
            continue;
        }
        for(unsigned i=0;i<o.arity;++i){auto h=p::Term::free("be_h"+std::to_string(i),t);args.push_back(h);holes.push_back({h,"Word"});}
        rules.push_back({p::Term::apply(o.op,args),holes});
    }
    auto goal=term(q.goal,t,env);auto r=p::Term::free("be_result",t);
    g::Plan plan(p::Theory{},{{{"select","Word",inputs,{{"Word",t,rules}}}}},q.height);
    g::Problem problem{inputs,{{0,r,inputs}},{{},p::equal(r,goal)}};
    return {t,std::move(env),inputs,goal,std::move(plan),problem,cost};
}
inline std::optional<p::Certificate> prove(const p::Term& a,const p::Term& b){
    auto goal=p::Judgment{{},p::equal(a,b)};p::Theory theory;auto cert=henpeck::algorithms::synthesis::default_verifier()(theory,goal,{},{});
    if(cert&&cert->claim==goal&&p::Kernel().check(theory,*cert))return cert;
    return {};
}
inline eq::Term graph_term(const Node& n,bool pattern=false){
    if(!n.list){if(pattern&&n.atom.starts_with("?"))return eq::Term::var(n.atom);return eq::Term::op("leaf_"+n.atom);}
    require(!n.children.empty(),"empty graph expression");std::vector<eq::Term> children;
    for(std::size_t i=1;i<n.children.size();++i)children.push_back(graph_term(n.children[i],pattern));
    return eq::Term::op(atom(n.children[0]),std::move(children));
}
inline Node graph_surface(const eq::Term& t){
    require(t.is_node(),"non-node extracted term");auto& n=t.as_node();
    if(n.children.empty()&&n.op.name.starts_with("leaf_"))return {n.op.name.substr(5),{},false};
    Node out{"",{{n.op.name,{},false}},true};for(auto& c:n.children)out.children.push_back(graph_surface(c));return out;
}
struct GraphCost{
    using cost_type=std::size_t;std::map<std::string,std::size_t> weights;
    std::size_t literal_cost(const eq::Literal&)const{return 1;}
    std::size_t symbol_cost(const eq::Symbol& s,std::size_t)const{
        if(s.name.starts_with("leaf_"))return numeral(s.name.substr(5))?1:0;
        auto i=weights.find(s.name);return i==weights.end()?1000001:i->second;
    }
};
struct RewriteResult{Node expression;std::string proof,rule_proofs;std::size_t admitted=0;};
inline RewriteResult rewrite(const Request& q,const Context& c){
    eq::EGraph graph;auto root=graph.add(graph_term(q.goal));std::vector<eq::RewriteRule> rules;
    std::string admissions="ABR1;";p::wire::num(admissions,q.rules.size());
    for(auto& r:q.rules){
        Env scope=c.env;auto lhs=term(r.lhs,c.type,scope,true);auto left=scope;
        auto rhs=term(r.rhs,c.type,scope,true);require(scope==left,"rewrite introduces unbound variable");
        // Rule proofs are independent universal equality certificates. Pattern
        // rules are only proposals; the extracted candidate must separately
        // prove equivalent to the original input.
        if(r.proof){auto proof=prove(lhs,rhs);require(proof.has_value(),"proof rewrite was not proved");p::field(admissions,p::serialize(*proof));}
        else p::field(admissions,"");
        p::wire::check_size(admissions,{});
        rules.emplace_back("rule"+std::to_string(rules.size()),graph_term(r.lhs,true),graph_term(r.rhs,true));
    }
    Node result=q.goal;
    if(!rules.empty()){
        try{std::size_t work=100000;for(unsigned i=0;i<6;++i){std::size_t changed=0;for(auto& r:rules)changed+=graph.apply_rule(r,2048,&work);graph.rebuild();if(!changed)break;}
            auto out=graph.extract(root,GraphCost{q.weights},std::size_t{100000000});result=graph_surface(out.term);
        }catch(const std::runtime_error&){result=q.goal;}
    }
    auto env=c.env;auto rhs=term(result,c.type,env);
    auto cert=prove(c.goal,rhs);if(!cert){result=q.goal;cert=prove(c.goal,c.goal);}
    require(cert.has_value(),"rewrite reflexivity proof failed");
    return {result,p::serialize(*cert),admissions,rules.size()};
}
struct Artifact{
    std::string plan,evidence,proof,candidate,rewritten,rewrite_proof,rule_proofs;
};
inline Artifact synthesize(const Request& q){
    auto c=context(q);auto rewritten=rewrite(q,c);g::Strategy strategy;
    strategy.max_candidates=8192;strategy.optimize=false;
    // Search is cost ordered. E-graph output is independently proved and
    // shipped, but does not bypass the grammar search or cost policy.
    // Use the checked Equinox extraction to break equal-cost ties in
    // Henpeck's own finite grammar frontier, never to skip cheaper terms
    // or to bypass membership and certificate validation.
    auto env=c.env;auto hint=term(rewritten.expression,c.type,env);
    std::vector<std::pair<g::Candidate,std::size_t>> ranked;p::Budget budget;
    for(auto& candidate:c.plan.frontiers().at(0)){g::Candidate v{candidate};ranked.emplace_back(v,c.cost(v,budget));}
    std::sort(ranked.begin(),ranked.end(),[&](const auto& a,const auto& b){
        if(a.second!=b.second)return a.second<b.second;
        if((a.first[0]==hint)!=(b.first[0]==hint))return a.first[0]==hint;
        return a.first<b.first;
    });
    std::vector<g::Candidate> prepared;for(auto& row:ranked)prepared.push_back(std::move(row.first));
    auto result=g::solve(c.plan,c.problem,c.cost,strategy,{}, {},&prepared);
    require(result.evidence.candidate&&result.evidence.proof,"Henpeck found no checked candidate in the bounded grammar");
    auto replay=g::replay(c.plan,c.problem,c.cost,result.evidence);
    require(replay.status==p::Status::Checked,"Henpeck synthesis replay failed");
    return {g::serialize_plan(c.plan),g::serialize_evidence(result.evidence),p::serialize(*result.evidence.proof),
            text(surface(result.evidence.candidate->at(0)))+"\n",text(rewritten.expression)+"\n",rewritten.proof,rewritten.rule_proofs};
}
inline void verify(const Request& q,const Artifact& a){
    auto c=context(q);
    require(a.plan==g::serialize_plan(c.plan),"synthesis plan mismatch");
    auto e=g::deserialize_evidence(a.evidence);require(e.candidate&&e.proof&&g::serialize_evidence(e)==a.evidence,"noncanonical or absent synthesis evidence");
    require(g::replay(c.plan,c.problem,c.cost,e).status==p::Status::Checked,"Henpeck evidence replay failed");
    require(a.proof==p::serialize(*e.proof)&&a.candidate==text(surface(e.candidate->at(0)))+"\n","candidate or certificate mismatch");
    auto expr_node=parse_expression(a.rewritten);require(text(expr_node)+"\n"==a.rewritten,"noncanonical rewrite");
    auto env=c.env;auto rhs=term(expr_node,c.type,env);auto proof=p::deserialize(a.rewrite_proof);
    require(p::serialize(proof)==a.rewrite_proof&&proof.claim==p::Judgment{{},p::equal(c.goal,rhs)}&&p::Kernel().check(p::Theory{},proof),"rewrite proof mismatch");
    // Replay the original per-rule certificates, not a fresh solver search.
    require(a.rule_proofs.starts_with("ABR1;"),"bad rule certificate bundle");p::Budget b;
    p::wire::Reader reader(std::string_view(a.rule_proofs).substr(5),b);
    require(reader.count()==q.rules.size(),"rule certificate count mismatch");
    for(auto& r:q.rules){
        Env scope=c.env;auto lhs=term(r.lhs,c.type,scope,true);auto left=scope;
        auto rr=term(r.rhs,c.type,scope,true);require(scope==left,"unbound rule variable");
        auto wire=reader.str();
        if(r.proof){auto cert=p::deserialize(wire);require(p::serialize(cert)==wire&&cert.claim==p::Judgment{{},p::equal(lhs,rr)}&&p::Kernel().check(p::Theory{},cert),"unproved rule");}
        else require(wire.empty(),"pattern-only rule claims a proof");
    }
    reader.end();
}
inline std::string read(const std::filesystem::path& path,std::size_t max=16u<<20){
    std::ifstream in(path,std::ios::binary);require(bool(in),"cannot open file");std::string s;char buf[4096];
    while(in.read(buf,sizeof buf)||in.gcount()){require(static_cast<std::size_t>(in.gcount())<=max-s.size(),"input byte limit");s.append(buf,in.gcount());}
    require(in.eof()&&!in.bad(),"input read error");return s;
}
inline void write(const std::filesystem::path& path,const std::string& s){
    std::ofstream out(path,std::ios::binary);require(bool(out),"cannot open output");out.write(s.data(),static_cast<std::streamsize>(s.size()));out.close();require(bool(out),"output write error");
}
inline void write_artifact(const std::filesystem::path& d,const Artifact& a){
    write(d/"plan.hgp",a.plan);write(d/"evidence.hge",a.evidence);write(d/"proof.fsp",a.proof);write(d/"candidate.sexp",a.candidate);write(d/"rewritten.sexp",a.rewritten);write(d/"rewrite.fsp",a.rewrite_proof);write(d/"rules.proofs",a.rule_proofs);
}
inline Artifact read_artifact(const std::filesystem::path& d){
    return {read(d/"plan.hgp"),read(d/"evidence.hge"),read(d/"proof.fsp"),read(d/"candidate.sexp",65536),read(d/"rewritten.sexp",65536),read(d/"rewrite.fsp"),read(d/"rules.proofs")};
}
} // namespace archbe
