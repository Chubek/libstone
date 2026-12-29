#pragma once
#include "GrammarText.hpp"
namespace henpeck::algorithms::synthesis {
// Standalone single-function SyGuS command frontend, using the existing
// typed grammar/profile rather than an untyped string substitution.
namespace sygus_detail {
struct Sexp {
    std::string atom;
    std::vector<Sexp> list;
    std::size_t begin=0,end=0;
    bool compound=false;
};
class Reader{
    std::string_view text_;
    p::Budget& b_;
    std::size_t pos_=0,nodes_=0;
public:
    Reader(std::string_view text,p::Budget& b):text_(text),b_(b){p::bounded(text.size()<=b.limits().bytes,"SyGuS source limit");}
    void white(){
        while(pos_<text_.size()){
            b_.tick();auto c=text_[pos_];
            if(c==';'){while(pos_<text_.size()&&text_[pos_]!='\n'){b_.tick();++pos_;}}
            else if(c==' '||c=='\t'||c=='\n'||c=='\r')++pos_;
            else break;
        }
    }
    bool done(){white();return pos_==text_.size();}
    Sexp read(std::size_t depth=1){
        white();b_.depth(depth);b_.tick();p::bounded(nodes_++<b_.limits().nodes,"SyGuS node limit");
        p::require(pos_<text_.size(),"truncated SyGuS input");
        Sexp x;x.begin=pos_;
        if(text_[pos_]=='('){
            x.compound=true;++pos_;
            while(true){white();p::require(pos_<text_.size(),"unterminated SyGuS list");if(text_[pos_]==')'){++pos_;break;}x.list.push_back(read(depth+1));}
        }else{
            while(pos_<text_.size()){
                const auto c=text_[pos_];
                if(c=='('||c==')'||c==';'||c==' '||c=='\t'||c=='\r'||c=='\n')break;
                p::require(c>=33&&c<=126&&c!='"'&&c!='|',"unsupported SyGuS token");
                b_.tick();++pos_;
            }
            p::require(pos_>x.begin&&pos_-x.begin<=4096,"invalid SyGuS atom");x.atom=std::string(text_.substr(x.begin,pos_-x.begin));
        }
        x.end=pos_;return x;
    }
};
inline const std::string& atom(const Sexp& x){p::require(!x.compound,"expected SyGuS atom");return x.atom;}
inline const std::vector<Sexp>& list(const Sexp& x){p::require(x.compound,"expected SyGuS list");return x.list;}
inline bool digits(const std::string& x){return !x.empty()&&std::all_of(x.begin(),x.end(),[](char c){return c>='0'&&c<='9';});}
inline std::size_t width(const Sexp& x,p::Budget& b){
    auto s=atom(x);p::require(digits(s)&&s.size()<=4,"invalid BitVec width");
    auto n=std::stoul(s);p::require(n>0&&n<=4096,"invalid BitVec width");p::bounded(n<=b.limits().bits,"BitVec width budget");return n;
}
inline void symbol(const std::string& n){
    p::check_name(n);
    static const std::set<std::string> reserved{"true","false","Bool","Int","Nat","_","and","or","not","ite","bvnot","bvand","bvor","bvxor","bvadd","bvsub","bvmul","bvneg","bvshl","bvlshr","bvult","bvule","-"};
    p::require(!reserved.count(n)&&!digits(n)&&!(n.front()=='-'&&digits(n.substr(1)))&&
               n!="$sygus_result"&&n.compare(0,12,"$sygus_call.")!=0,"reserved SyGuS symbol");
}
inline p::Type type(const Sexp& x,p::Budget& b){
    if(x.compound){
        auto& a=list(x);p::require(a.size()==3&&atom(a[0])=="_"&&atom(a[1])=="BitVec","unsupported indexed sort");
        return p::Type::bits(width(a[2],b));
    }
    auto name=atom(x);
    if(name=="Int")return p::Type::integer();
    if(name=="Bool")return p::Type::boolean();
    throw p::Error("unsupported SyGuS sort");
}
inline p::Term numeral(const std::string& s,p::Budget& b){
    p::bounded(s.size()<=1235,"SyGuS numeral budget");
    p::require(digits(s)&&(s.size()==1||s[0]!='0'),"invalid SyGuS numeral");
    return p::Term::number(p::checked_integer(p::Integer(s),b));
}
class Elaborator {
    p::Budget& b_;
    std::map<std::string,p::Term> vars_;
    std::string function_;
    const std::vector<p::Term>& formals_;
    std::vector<Application> calls_;
    p::Term result_;
    std::function<std::optional<p::Term>(const std::string&,const std::vector<p::Term>&)> external_;
public:
    Elaborator(p::Budget& b,const std::vector<p::Term>& vars,std::string name,
               const std::vector<p::Term>& params,p::Term result)
       :b_(b),function_(std::move(name)),formals_(params),result_(std::move(result)){
        for(const auto& v:vars)vars_.emplace(v.symbol(),v);
    }
    void set_external(std::function<std::optional<p::Term>(const std::string&,const std::vector<p::Term>&)> external){
        external_=std::move(external);
    }
    bool has_calls()const{return !calls_.empty();}
    std::vector<Application> take_calls(){return std::move(calls_);}
    p::Term call(std::vector<p::Term> args){
        p::require(args.size()==formals_.size(),"synth-fun call arity mismatch");
        for(std::size_t i=0;i<args.size();++i){
            b_.tick();
            p::require(args[i].type()==formals_[i].type(),"synth-fun argument sort mismatch");
        }
        p::bounded(calls_.size()<std::min<std::size_t>(256,b_.limits().nodes),"synth-fun application limit");
        auto site=calls_.empty()?result_:p::Term::free("$sygus_call."+std::to_string(calls_.size()),result_.type());
        calls_.push_back({site,std::move(args)});
        return site;
    }
    p::Term term(const Sexp& e,std::size_t depth=1){
        b_.tick();b_.depth(depth);
        if(!e.compound){
            auto n=atom(e);
            auto it=vars_.find(n);if(it!=vars_.end())return it->second;
            if(n==function_&&formals_.empty())return call({});
            if(external_){auto x=external_(n,{});if(x)return *x;}
            if(n=="true"||n=="false")return p::Term::truth(n=="true");
            if(digits(n))return numeral(n,b_);
            if(n.size()>2&&(n.substr(0,2)=="#b"||n.substr(0,2)=="#x")){
                const auto radix=n[1]=='b'?1u:4u;
                const auto w=(n.size()-2)*radix;
                p::bounded(w<=4096&&w<=b_.limits().bits,"bitvector literal width");
                p::Integer v(0);
                for(auto c:n.substr(2)){
                    b_.tick();auto d=std::string("0123456789abcdef").find(c);
                    if(c>='A'&&c<='F')d=static_cast<std::size_t>(c-'A'+10);
                    p::require(d<(1u<<radix),"invalid bitvector digit");
                    v=(v<<radix)+p::Integer(static_cast<std::int64_t>(d));
                }
                return p::Term::number(v,p::Type::bits(w));
            }
            throw p::Error("unknown SyGuS symbol: "+n);
        }
        const auto& xs=list(e);p::require(!xs.empty(),"empty SyGuS term");
        const auto op=atom(xs[0]);
        if(op=="_"){
            p::require(xs.size()==3,"invalid indexed literal");auto n=atom(xs[1]);
            p::require(n.substr(0,2)=="bv"&&digits(n.substr(2)),"unsupported indexed literal");
            auto w=width(xs[2],b_);
            p::bounded(n.size()<=1237,"bitvector literal digit budget");
            return p::Term::number(p::Integer(n.substr(2)),p::Type::bits(w));
        }
        std::vector<p::Term> args;
        for(std::size_t i=1;i<xs.size();++i)args.push_back(term(xs[i],depth+1));
        if(op==function_)return call(std::move(args));
        if(external_){auto x=external_(op,args);if(x)return *x;}
        if(op=="-"){
            p::require(!args.empty()&&args.size()<=2&&args[0].type()==p::Type::integer(),"invalid integer minus");
            const auto kind=args.size()==1?p::Op::Neg:p::Op::Sub;
            return p::Term::apply(kind,std::move(args));
        }
        if(op=="ite"&&args.size()==3){
            p::require(args[0].type()==p::Type::boolean()&&args[1].type()==p::Type::boolean()&&args[2].type()==p::Type::boolean(),"only Boolean ite is supported");
            return p::disjunction(p::conjunction(args[0],args[1]),p::conjunction(p::negate(args[0]),args[2]));
        }
        static const std::map<std::string,p::Op> ops{{"+",p::Op::Add},{"*",p::Op::Mul},{"not",p::Op::Not},
            {"and",p::Op::And},{"or",p::Op::Or},{"=>",p::Op::Imp},{"=",p::Op::Equal},{"<",p::Op::Lt},{"<=",p::Op::Le},
            {"bvnot",p::Op::BvNot},{"bvand",p::Op::BvAnd},{"bvor",p::Op::BvOr},{"bvxor",p::Op::BvXor},{"bvadd",p::Op::Add},
            {"bvsub",p::Op::Sub},{"bvmul",p::Op::Mul},{"bvneg",p::Op::Neg},{"bvshl",p::Op::BvShl},{"bvlshr",p::Op::BvLShr},
            {"bvult",p::Op::BvUlt},{"bvule",p::Op::BvUle}};
        auto it=ops.find(op);p::require(it!=ops.end()&&!args.empty(),"unsupported SyGuS operator");
        const bool bv=op.substr(0,2)=="bv";
        if(bv||op=="+"||op=="*"||op=="<"||op=="<="){
            for(const auto& a:args)p::require(a.type().kind()==(bv?p::Sort::BitVector:p::Sort::Int),"operator family sort mismatch");
        }
        if(op=="and"||op=="or"||op=="+"||op=="*"){
            p::require(args.size()>=2,"operator requires at least two operands");
            auto out=args.front();for(std::size_t i=1;i<args.size();++i)out=p::binary(it->second,out,args[i]);
            return out;
        }
        return p::Term::apply(it->second,std::move(args));
    }
};
}
struct SygusProblem {std::string function;Query query;};
inline SygusProblem parse_sygus(std::string_view source,p::Limits limits={}){
    using namespace sygus_detail;
    p::Budget b(limits);Reader reader(source,b);
    std::string function;std::vector<p::Term> formals,vars;
    std::optional<p::Type> output;std::optional<Sexp> grammar_source,declared_nts;
    std::vector<Sexp> constraints,assumptions;
    bool checked=false,logic=false;
    std::set<std::string> names;
    while(!reader.done()){
        auto root=reader.read();const auto& xs=list(root);
        p::require(!checked&&!xs.empty(),"trailing command after check-synth");
        auto cmd=atom(xs[0]);
        if(cmd=="set-logic"){p::require(!logic&&xs.size()==2&&(atom(xs[1])=="ALL"||atom(xs[1])=="LIA"||atom(xs[1])=="NIA"||atom(xs[1])=="BV"),"unsupported or repeated logic");logic=true;}
        else if(cmd=="synth-fun"){
            p::require(!output&&(xs.size()==5||xs.size()==6),"expected one synth-fun with explicit grammar");
            function=atom(xs[1]);symbol(function);
            p::require(names.insert(function).second,"duplicate function name");
            std::set<std::string> local;
            for(const auto& formal:list(xs[2])){
                p::bounded(formals.size()<64,"SyGuS formal limit");
                const auto& f=list(formal);p::require(f.size()==2,"invalid formal declaration");
                auto name=atom(f[0]);symbol(name);
                p::require(local.insert(name).second&&name!=function,"duplicate or reserved formal");
                formals.push_back(p::Term::free(name,type(f[1],b)));
            }
            output=type(xs[3],b);
            if(xs.size()==6)declared_nts=xs[4];
            grammar_source=xs.back();
        }else if(cmd=="declare-var"){
            p::bounded(vars.size()<64,"SyGuS variable limit");
            p::require(xs.size()==3,"invalid declare-var");auto name=atom(xs[1]);symbol(name);
            p::require(names.insert(name).second,"duplicate variable");vars.push_back(p::Term::free(name,type(xs[2],b)));
        }else if(cmd=="constraint"||cmd=="assume"){
            p::require(xs.size()==2,"invalid constraint");(cmd=="constraint"?constraints:assumptions).push_back(xs[1]);
        }else if(cmd=="check-synth"){p::require(xs.size()==1,"invalid check-synth");checked=true;}
        else throw p::Error("unsupported SyGuS command: "+cmd);
    }
    p::require(checked&&output&&grammar_source&&!constraints.empty(),"incomplete SyGuS program");
    auto result=p::Term::free("$sygus_result",*output);
    Elaborator elaborator(b,vars,function,formals,result);
    p::Judgment judgment{{},p::Term::truth(true)};
    for(const auto& x:assumptions)judgment.assumptions.insert(elaborator.term(x));
    p::require(!elaborator.has_calls(),"assumption must not call synthesized function");
    for(const auto& x:constraints){
        auto t=elaborator.term(x);judgment.conclusion=p::conjunction(judgment.conclusion,t);
    }
    auto calls=elaborator.take_calls();
    p::require(!calls.empty(),"constraint does not call synthesized function");
    auto grammar_limits=limits;grammar_limits.steps-=b.used();
    GrammarReader grammar_reader(source.substr(grammar_source->begin,grammar_source->end-grammar_source->begin),formals,grammar_limits);
    auto grammar=grammar_reader.parse();
    b.tick(grammar_reader.steps());
    if(declared_nts){
        const auto& ds=list(*declared_nts);
        p::require(ds.size()==grammar.nonterminals.size(),"SyGuS grammar predeclaration count");
        for(std::size_t i=0;i<ds.size();++i){
            const auto& d=list(ds[i]);p::require(d.size()==2&&atom(d[0])==grammar.nonterminals[i].name&&type(d[1],b)==grammar.nonterminals[i].type,"grammar predeclaration mismatch");
        }
    }
    for(const auto& nt:grammar.nonterminals){
        symbol(nt.name);
        p::require(nt.type.kind()!=p::Sort::Nat,"standalone SyGuS does not support Nat");
        for(const auto& formal:formals)p::require(nt.name!=formal.symbol(),"grammar nonterminal shadows formal");
    }
    Query q{std::move(grammar),std::move(vars),result,std::move(judgment),FunctionTemplate{std::move(formals),std::move(calls)}};
    CheckedGrammar valid(q,p::Theory{},b);(void)valid;
    return {std::move(function),std::move(q)};
}
}
