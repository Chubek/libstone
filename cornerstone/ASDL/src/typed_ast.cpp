#include <asdl/typed_ast.hpp>
#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <stdexcept>
namespace asdl {
namespace {
using rewrite::Term;
void expect(bool b,std::string message){if(!b)throw std::invalid_argument(std::move(message));}
const std::string& atom(const Term& t){
    expect(!t.list&&!t.atom.empty()&&t.children.empty(),"expected atom");
    return t.atom;
}
bool head(const Term& t,std::string_view name){
    return t.list&&!t.children.empty()&&!t.children[0].list&&t.children[0].atom==name;
}
bool ident(std::string_view name){
    auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    return !name.empty()&&name.size()<=256&&alpha(name[0])&&std::all_of(name.begin()+1,name.end(),[&](char c){
        return alpha(c)||(c>='0'&&c<='9')||c=='.'||c=='-';
    });
}
bool var(const Term& t){return !t.list&&t.atom.size()>1&&t.atom[0]=='?'&&ident(std::string_view(t.atom).substr(1));}
template<class N> N number(const Term& t){
    const auto& s=atom(t);N n{};auto [end,ec]=std::from_chars(s.data(),s.data()+s.size(),n);
    expect(ec==std::errc{}&&end==s.data()+s.size()&&std::to_string(n)==s,"invalid canonical integer");return n;
}
Term leaf(std::string n){return {std::move(n),{},false};}
using Types=std::map<std::string,std::size_t>;
void type_pattern(const Term& t,const Types& types,std::size_t depth=1){
    expect(depth<=64,"semantic type complexity limit");
    if(var(t))return;
    if(!t.list){auto i=types.find(atom(t));expect(i!=types.end()&&i->second==0,"unknown or nonnullary semantic type");return;}
    expect(!t.children.empty(),"empty semantic type application");
    auto i=types.find(atom(t.children[0]));expect(i!=types.end()&&i->second==t.children.size()-1&&i->second>0,"semantic type arity mismatch");
    for(std::size_t j=1;j<t.children.size();++j)type_pattern(t.children[j],types,depth+1);
}
std::string spelling(const Term& t){
    if(!t.list)return atom(t);
    std::string s=atom(t.children.at(0))+"<";
    for(std::size_t i=1;i<t.children.size();++i){if(i>1)s+=',';s+=spelling(t.children[i]);expect(s.size()<=4096,"semantic type spelling limit");}
    return s+">";
}
using Bindings=std::map<std::string,Term>;
void unify(const Term& pattern,const Term& type,Bindings& env){
    if(var(pattern)){auto [it,new_value]=env.emplace(pattern.atom,type);expect(new_value||it->second==type,"semantic type variable mismatch: "+pattern.atom);return;}
    expect(pattern.list==type.list&&pattern.atom==type.atom&&pattern.children.size()==type.children.size(),"semantic type mismatch");
    for(std::size_t i=0;i<pattern.children.size();++i)unify(pattern.children[i],type.children[i],env);
}
Term instantiate_bounded(const Term& p,const Bindings& env,std::size_t depth,std::size_t& bytes,bool substitute){
    expect(depth<=64,"semantic type depth limit");
    if(substitute&&var(p)){
        auto i=env.find(p.atom);expect(i!=env.end(),"unbound result type variable: "+p.atom);
        return instantiate_bounded(i->second,env,depth,bytes,false);
    }
    expect(p.atom.size()+2<=4096-bytes,"semantic type complexity limit");
    bytes+=p.atom.size()+2;
    Term r{p.atom,{},p.list};
    for(const auto& child:p.children)r.children.push_back(instantiate_bounded(child,env,depth+1,bytes,substitute));
    return r;
}
Term instantiate(const Term& p,const Bindings& env){
    std::size_t bytes=0;
    return instantiate_bounded(p,env,1,bytes,true);
}
bool seq(const Field& f){return f.qualifier=='*'||f.qualifier=='+';}
bool hex_payload(const std::string& s){
    return !s.empty()&&s[0]=='x'&&s.size()%2==1&&std::all_of(s.begin()+1,s.end(),[](char c){return(c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
void primitive(const Field& f,const Term& t){
    expect(t.list&&t.children.size()==2,"invalid scalar encoding for "+f.name);
    const auto& p=atom(t.children[0]);const auto& v=atom(t.children[1]);
    if(f.type=="int"||f.type=="size"||f.type=="uint"||f.type=="usize"){
        expect(p=="int","expected integer encoding");auto n=number<std::int64_t>(t.children[1]);
        expect((f.type!="uint"&&f.type!="usize")||n>=0,"unsigned field cannot be negative");
    }else if(f.type=="bool"){expect(p=="bool"&&(v=="true"||v=="false"),"expected boolean encoding");}
    else if(f.type=="real"){
        expect(p=="real"&&v.size()==17&&hex_payload(v),"expected binary64 encoding");
        std::uint64_t bits=0;auto [last,ec]=std::from_chars(v.data()+1,v.data()+v.size(),bits,16);
        expect(ec==std::errc{}&&last==v.data()+v.size()&&std::isfinite(std::bit_cast<double>(bits)),"nonfinite real encoding");
        expect(bits!=UINT64_C(0x8000000000000000),"noncanonical negative zero");
    }else if(f.type=="string"||f.type=="identifier"||f.type=="path"||f.type=="buffer"||f.type=="regexp"||f.type=="sexpr"){
        expect(p=="string"&&hex_payload(v),"expected hexadecimal string encoding");
    }else throw std::invalid_argument("unsupported scalar type: "+f.type);
}
std::vector<const Field*> fields(const Schema& schema,std::string_view ty,std::string_view tag){
    auto i=schema.types.find(std::string(ty));expect(i!=schema.types.end(),"unknown ASDL type: "+std::string(ty));
    const auto& def=schema.definitions[i->second];std::vector<const Field*> result;
    if(def.kind==DefinitionKind::product){
        expect(tag=="@product","expected product tag");for(const auto& f:def.fields)result.push_back(&f);
    }else{
        auto c=std::find_if(def.constructors.begin(),def.constructors.end(),[&](const auto& v){return v.name==tag;});
        expect(c!=def.constructors.end(),"unknown ASDL constructor: "+std::string(tag));
        for(const auto& f:c->fields)result.push_back(&f);
    }
    for(const auto& f:def.attributes)result.push_back(&f);
    return result;
}
}
TypedModel::TypedModel(Schema schema,std::string_view model,rewrite::Limits limits):schema_(std::move(schema)){
    validate(schema_);auto m=rewrite::parse(model,limits);expect(head(m,"model"),"expected (model ...)");
    for(std::size_t i=1;i<m.children.size();++i){
        const auto& d=m.children[i];if(!head(d,"type"))continue;
        expect(d.children.size()==3&&ident(atom(d.children[1]))&&atom(d.children[1])!="_","invalid semantic type declaration");
        auto n=number<std::size_t>(d.children[2]);
        expect(n<=64&&types_.size()<1024&&types_.emplace(atom(d.children[1]),n).second,"invalid or duplicate semantic type declaration");
    }
    expect(!types_.empty(),"empty semantic model");
    for(std::size_t i=1;i<m.children.size();++i){
        const auto& d=m.children[i];if(head(d,"type"))continue;
        expect(head(d,"signature")&&d.children.size()>=4,"invalid semantic signature");
        const auto& ty=atom(d.children[1]);const auto& tag=atom(d.children[2]);auto fs=fields(schema_,ty,tag);
        Signature signature;signature.result=d.children[3];type_pattern(signature.result,types_);
        bool effect_seen=false;
        for(std::size_t j=4;j<d.children.size();++j){
            const auto& clause=d.children[j];
            if(head(clause,"effects")){
                expect(!effect_seen,"duplicate effects clause");effect_seen=true;signature.effects.clear();
                for(std::size_t k=1;k<clause.children.size();++k){const auto& e=atom(clause.children[k]);expect(ident(e)&&signature.effects.insert(e).second,"invalid or duplicate effect");}
                continue;
            }
            expect(clause.list&&clause.children.size()==3,"invalid field type constraint");
            const auto& mode=atom(clause.children[0]);expect(mode=="one"||mode=="each"||mode=="optional","unknown field type constraint");
            const auto& name=atom(clause.children[1]);
            auto f=std::find_if(fs.begin(),fs.end(),[&](const auto* field){return field->name==name;});
            expect(f!=fs.end()&&schema_.types.count((*f)->type),"constraint requires declared AST child");
            expect((mode=="each"&&seq(**f))||(mode=="optional"&&(*f)->qualifier=='?')||(mode=="one"&&!seq(**f)&&(*f)->qualifier!='?'),"field constraint cardinality mismatch");
            type_pattern(clause.children[2],types_);
            expect(signature.fields.emplace(name,Input{mode,clause.children[2]}).second,"duplicate field constraint");
        }
        expect(signatures_.emplace(std::make_pair(ty,tag),std::move(signature)).second,"duplicate semantic signature");
    }
}
TypedAST TypedModel::check_impl(const Term& root,rewrite::Limits limits,bool infer) const{
    (void)rewrite::print(root,limits);
    TypedAST answer{root,{}, {},0};
    std::function<Term(Term&,std::set<std::string>&)> visit;
    visit=[&](Term& n,std::set<std::string>& effects)->Term{
        expect(head(n,"node")&&n.children.size()>=4,"expected typed AST node");
        expect(++answer.nodes<=limits.nodes,"typed AST node limit");
        auto ty=atom(n.children[1]);auto tag=atom(n.children[2]);auto fs=fields(schema_,ty,tag);
        expect(n.children.size()==fs.size()+4,"AST field count mismatch");
        auto rule=signatures_.find({ty,tag});
        expect(rule!=signatures_.end(),"missing semantic signature: "+ty+"."+tag);
        Bindings env;
        for(std::size_t i=0;i<fs.size();++i){
            const auto& f=*fs[i];auto& row=n.children[i+4];
            expect(head(row,"field")&&row.children.size()==3&&atom(row.children[1])==f.name,"AST field order/name mismatch");
            expect(!f.executable_refinement,"native typed model requires external executable refinement handler");
            auto constraint=rule->second.fields.find(f.name);
            auto element=[&](Term& v){
                if(schema_.types.count(f.type)){
                    expect(head(v,"node")&&v.children.size()>=4&&atom(v.children[1])==f.type,"structural child type mismatch");
                    auto semantic=visit(v,effects);
                    if(constraint!=rule->second.fields.end())unify(constraint->second.type,semantic,env);
                }else primitive(f,v);
            };
            auto& v=row.children[2];
            if(seq(f)){
                expect(head(v,"seq"),"expected sequence field");
                expect(f.qualifier!='+'||v.children.size()>1,"nonempty sequence required");
                for(std::size_t k=1;k<v.children.size();++k)element(v.children[k]);
            }else if(head(v,"nil")){
                expect(f.qualifier=='?'&&v.children.size()==1,"unexpected optional nil");
            }else element(v);
        }
        auto semantic=instantiate(rule->second.result,env);
        type_pattern(semantic,types_);auto actual=spelling(semantic);
        auto claimed=atom(n.children[3]);
        expect((infer&&claimed=="_")||claimed==actual,"forged or incorrect semantic annotation at "+ty+"."+tag);
        n.children[3]=leaf(actual);
        effects.insert(rule->second.effects.begin(),rule->second.effects.end());
        return semantic;
    };
    answer.type=spelling(visit(answer.tree,answer.effects));
    (void)rewrite::print(answer.tree,limits);return answer;
}
TypedAST TypedModel::check(const Term& root,rewrite::Limits limits) const{
    return check_impl(root,limits,true);
}
TypedAST TypedModel::apply(const Term& root,std::string_view provider,std::string_view source,std::string_view language,rewrite::Limits limits) const{
    auto before=check(root,limits);
    Term proposed;
    if(provider=="pattern") proposed=rewrite::pattern(before.tree,rewrite::rules(source,limits),limits);
    else if(provider=="egraph"){
        expect(before.pure(),"e-graph rewriting requires an explicitly pure typed AST");
        proposed=rewrite::egraph(before.tree,rewrite::rules(source,limits),limits);
    }else if(provider=="datalog")proposed=rewrite::datalog(before.tree,source,limits);
    else if(provider=="script")proposed=rewrite::script(before.tree,language,source,limits);
    else throw std::invalid_argument("unknown AST rewrite provider");
    auto after=check_impl(proposed,limits,false);
    expect(atom(after.tree.children[1])==atom(before.tree.children[1]),"rewrite changed structural root type");
    expect(after.type==before.type,"rewrite changed semantic root type");
    expect(after.effects==before.effects,"rewrite changed declared effects");
    return after;
}
}
