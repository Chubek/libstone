#pragma once
#include <libproof/LibProof.hpp>
#include <cctype>
#include <string_view>

namespace henpeck::plugins {
namespace p = Firestone::proof;

// The language is a finite many-sorted constructor signature with a designated
// start sort. All denotations are finite expressions of Bool/Int/Nat terms.
// Recursive syntax does NOT add an unchecked inductive or recursor to HOL.
struct SyntaxSort { std::string name; p::Type denotation; };
struct Field { std::string name, sort; };
struct Constructor {
    std::string name, result;
    std::vector<Field> fields;
    p::Term semantics;
};
struct Language {
    std::string name, start;
    std::vector<SyntaxSort> sorts;
    std::vector<Constructor> constructors;
};
struct Law {
    std::string name;
    p::Judgment goal;
    p::Certificate proof;
};
using Files = std::map<std::string,std::string>;

inline bool ascii_name(std::string_view s) {
    auto letter=[](char c){ return (c>='a'&&c<='z')||(c>='A'&&c<='Z'); };
    auto digit=[](char c){ return c>='0'&&c<='9'; };
    if(s.empty() || s.size()>64 || !letter(s.front())) return false;
    return std::all_of(s.begin()+1,s.end(),[&](char c){return letter(c)||digit(c)||c=='_';});
}
// Qualified theorem names may contain dots and hyphens, but never path
// separators, a leading dot or unbounded file names.
inline bool proof_name(std::string_view s){
    if(s.empty()||s.size()>192||s.front()=='.')return false;
    return std::all_of(s.begin(),s.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||
        (c>='0'&&c<='9')||c=='_'||c=='.'||c=='-';});
}
inline bool scalar(std::string_view s){return s=="Int"||s=="Nat"||s=="Bool";}
inline bool scalar(const p::Type& t){return t.kind()==p::Sort::Int||t.kind()==p::Sort::Nat||t.kind()==p::Sort::Bool;}
inline p::Type scalar_type(std::string_view s) {
    if(s=="Int")return p::Type::integer();
    if(s=="Nat")return p::Type::natural();
    if(s=="Bool")return p::Type::boolean();
    throw p::Error("unknown scalar sort");
}
inline std::string scalar_name(const p::Type& t) {
    p::require(scalar(t),"unsupported denotation");
    return p::print(t);
}
inline std::string q(std::string_view s) {
    // All generated source metadata uses printable ASCII. JSON serializer also
    // escapes arbitrary bytes in diagnostics, not just quotes and backslashes.
    static constexpr char hex[]="0123456789abcdef";
    std::string out="\"";
    for(unsigned char c:s){
        if(c=='"'||c=='\\'){out+='\\';out+=char(c);}
        else if(c<32||c>=127){out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}
        else out+=char(c);
    }
    return out+'"';
}
inline std::string replay_metadata(const p::Theory& theory,const p::Policy& policy,std::size_t limit){
    std::string out=std::string("\"foundation\":")+
        q(theory.logic()==p::Logic::ClassicalHOL?"HOL.classical.1":"HOL.intuitionistic.1")+
        ",\"policy\":{\"allow_classical\":"+(policy.allow_classical?"true":"false")+",\"allowed_axioms\":[";
    bool first=true;
    for(const auto& axiom:policy.allowed_axioms){
        p::bounded(axiom.size()<=limit,"replay metadata byte limit");
        if(!first)out+=",";
        first=false;
        out+=q(axiom);
        p::bounded(out.size()<=limit,"replay metadata byte limit");
    }
    out+="]}";
    p::bounded(out.size()<=limit,"replay metadata byte limit");
    return out;
}
inline std::string constructor_symbol(const Language& l,const Constructor& c) {
    return l.name+".eval."+c.name;
}
inline std::string semantic_op(p::Op op) {
    switch(op){
    case p::Op::Imp:return "imp";case p::Op::And:return "and";case p::Op::Or:return "or";case p::Op::Not:return "not";
    case p::Op::Equal:return "eq";case p::Op::Le:return "le";case p::Op::Lt:return "lt";
    case p::Op::Add:return "add";case p::Op::Sub:return "sub";case p::Op::Mul:return "mul";case p::Op::Neg:return "neg";case p::Op::Succ:return "succ";
    default:throw p::Error("unsupported constructor denotation operator");
    }
}
inline void validate_semantics(const p::Term& t,const std::set<p::Term>& variables,p::Budget& b) {
    b.tick(); b.depth(t.depth());
    p::require(scalar(t.type()),"non-scalar constructor denotation");
    switch(t.op()){
    case p::Op::Free: p::require(variables.count(t)&&!t.contains_local(),"unbound constructor denotation variable");break;
    case p::Op::Number: p::bounded(p::Integer(t.symbol()).bit_length()<=b.limits().bits,"literal exceeds bit budget");break;
    case p::Op::True: case p::Op::False: break;
    default: (void)semantic_op(t.op());break;
    }
    for(const auto& child:t.args())validate_semantics(child,variables,b);
}
inline std::string semantic_json(const p::Term& t) {
    if(t.op()==p::Op::Free)return "[\"var\","+q(t.symbol())+"]";
    if(t.op()==p::Op::Number)return "[\"number\","+q(t.symbol())+"]";
    if(t.op()==p::Op::True||t.op()==p::Op::False)return t.op()==p::Op::True?"[\"bool\",true]":"[\"bool\",false]";
    std::string s="["+q(semantic_op(t.op()));
    for(const auto& child:t.args())s+=","+semantic_json(child);
    return s+"]";
}

inline std::string semantic_types_json(const p::Term& t) {
    std::string s="["+q(scalar_name(t.type()))+",[";
    bool first=true;
    for(const auto& child:t.args()){if(!first)s+=",";first=false;s+=semantic_types_json(child);}
    return s+"]]";
}

class CompiledLanguage {
    Language spec_;
    p::Theory theory_;
    std::map<std::string,p::Type> sorts_;
    std::map<std::string,std::size_t> constructors_;
    p::Limits limits_;
    p::Type type_of(std::string_view name) const {
        if(scalar(name))return scalar_type(name);
        auto it=sorts_.find(std::string(name));
        p::require(it!=sorts_.end(),"unknown syntax sort");
        return it->second;
    }
public:
    explicit CompiledLanguage(Language spec,p::Theory base=p::Theory{},p::Limits limits={})
        :spec_(std::move(spec)),theory_(std::move(base)),limits_(limits){
        p::require(ascii_name(spec_.name),"unsafe language name");
        p::bounded(!spec_.sorts.empty()&&spec_.sorts.size()<=128&&spec_.constructors.size()<=1024,"signature bounds");
        p::Budget budget(limits_);
        for(const auto& sort:spec_.sorts){
            p::require(ascii_name(sort.name)&&!scalar(sort.name)&&scalar(sort.denotation),"invalid syntax sort");
            p::require(sorts_.emplace(sort.name,sort.denotation).second,"duplicate syntax sort");
        }
        p::require(sorts_.count(spec_.start),"invalid start sort");
        for(std::size_t i=0;i<spec_.constructors.size();++i){
            const auto& c=spec_.constructors[i];
            p::require(ascii_name(c.name)&&constructors_.emplace(c.name,i).second,"invalid or duplicate constructor");
            p::require(sorts_.count(c.result)&&type_of(c.result)==c.semantics.type(),"constructor result mismatch");
            p::bounded(c.fields.size()<=32,"constructor arity limit");
            std::set<std::string> names;
            std::set<p::Term> vars;
            std::vector<p::Term> ordered;
            for(const auto& f:c.fields){
                p::require(ascii_name(f.name)&&names.insert(f.name).second,"invalid or duplicate field");
                ordered.push_back(p::Term::free(f.name,type_of(f.sort)));
                vars.insert(ordered.back());
            }
            validate_semantics(c.semantics,vars,budget);
            p::Term closed=c.semantics;
            for(auto j=ordered.rbegin();j!=ordered.rend();++j)closed=p::lambda(*j,closed,budget);
            auto symbol=constructor_symbol(spec_,c);
            auto existing=theory_.definitions().find(symbol);
            if(existing!=theory_.definitions().end())
                p::require(existing->second==closed,"existing constructor definition differs");
            else theory_=theory_.with_definition(symbol,closed,limits_);
        }
        // Least fixed point of productive syntax sorts. A recursive cycle
        // without any finite inhabitant is rejected, including unreachable sorts.
        std::set<std::string> inhabited;
        for(bool changed=true;changed;){
            changed=false;
            for(const auto& c:spec_.constructors){
                if(std::all_of(c.fields.begin(),c.fields.end(),[&](const Field& f){return scalar(f.sort)||inhabited.count(f.sort);}))
                    changed=inhabited.insert(c.result).second||changed;
            }
        }
        p::require(inhabited.size()==sorts_.size(),"uninhabited syntax sort");
        // Force canonical identity construction now, before artifacts can be returned.
        (void)theory_.identity(limits_);
    }
    const Language& language()const noexcept{return spec_;}
    const p::Theory& theory()const noexcept{return theory_;}
    const p::Limits& limits()const noexcept{return limits_;}
    const Constructor& constructor(std::string_view name)const {
        auto it=constructors_.find(std::string(name));
        p::require(it!=constructors_.end(),"unknown constructor");
        return spec_.constructors[it->second];
    }
    p::Type denotation(std::string_view sort)const{return type_of(sort);}
    // The published laws are exact, caller-supplied obligations. Attaching
    // a proved law does not certify completeness/correctness of an emitter.
    p::Theorem check(const Law& law,p::Policy policy={}) const {
        p::require(proof_name(law.name),"invalid law name");
        p::require(law.goal==law.proof.claim,"law and certificate claims differ");
        auto result=p::Kernel().check(theory_,law.proof,policy,limits_);
        if(!result)throw p::Error("law "+law.name+": "+result.diagnostic.message,result.diagnostic.status);
        return *result.theorem;
    }
    std::string manifest(bool include_term_types=false)const {
        std::string out="{\"version\":1,\"language\":"+q(spec_.name)+",\"start\":"+q(spec_.start)+",\"sorts\":{";
        bool first=true;
        for(const auto& s:spec_.sorts){if(!first)out+=",";first=false;out+=q(s.name)+":"+q(scalar_name(s.denotation));}
        out+="},\"constructors\":{";
        first=true;
        for(const auto& c:spec_.constructors){
            if(!first)out+=",";
            first=false;
            out+=q(c.name)+":{\"result\":"+q(c.result)+",\"fields\":[";
            bool initial=true;
            for(const auto& f:c.fields){if(!initial)out+=",";initial=false;out+="["+q(f.name)+","+q(f.sort)+"]";}
            out+="],\"semantics\":"+semantic_json(c.semantics);
            if(include_term_types)out+=",\"semantic_types\":"+semantic_types_json(c.semantics);
            out+="}";
            p::bounded(out.size()<=limits_.bytes,"manifest byte limit");
        }
        return out+"}}\n";
    }
};
inline void bound_bundle(const Files& files,p::Limits limits){
    std::size_t total=0;
    for(const auto& item:files){
        p::bounded(item.second.size()<=limits.bytes-total,"generator bundle byte limit");
        total+=item.second.size();
    }
}
inline Files evidence(const CompiledLanguage& spec,const std::vector<Law>& laws,p::Policy policy={}) {
    Files files{{"semantics.json",spec.manifest()},{"theory.fst",p::serialize_theory(spec.theory(),spec.limits())}};
    std::string index="{\"version\":1,"+replay_metadata(spec.theory(),policy,spec.limits().bytes)+
        ",\"guarantee\":\"attached laws independently replay; emitter correctness is not proved\",\"open_obligations\":[\"parser correspondence\",\"evaluator and translation refinement\",\"resource equivalence\"],\"laws\":[";
    bool first=true;
    std::set<std::string> names;
    p::bounded(laws.size()<=spec.limits().nodes,"law count limit");
    std::size_t size=files.at("theory.fst").size()+files.at("semantics.json").size();
    for(const auto& law:laws){
        auto theorem=spec.check(law,policy);
        p::require(names.insert(law.name).second,"duplicate law");
        auto path=law.name+".fsp";
        auto bytes=p::serialize(law.proof,spec.limits());
        p::bounded(size<=spec.limits().bytes&&bytes.size()<=spec.limits().bytes-size,"evidence bundle byte limit");
        size+=bytes.size();
        files.emplace(path,std::move(bytes));
        if(!first)index+=",";
        first=false;
        index+="{\"name\":"+q(law.name)+",\"certificate\":"+q(path)+",\"status\":"+q(p::status_name(theorem.status()))+",\"judgment\":"+q(p::print(theorem.judgment()))+",\"axioms\":[";
        bool initial=true;
        for(const auto& a:theorem.dependencies()){if(!initial)index+=",";initial=false;index+=q(a);}
        index+="]}";
        p::bounded(size<=spec.limits().bytes&&index.size()<=spec.limits().bytes-size,"evidence bundle byte limit");
    }
    index+="]}\n";
    p::bounded(size<=spec.limits().bytes&&index.size()<=spec.limits().bytes-size,"evidence bundle byte limit");
    files.emplace("evidence.json",std::move(index));
    return files;
}
} // namespace henpeck::plugins
