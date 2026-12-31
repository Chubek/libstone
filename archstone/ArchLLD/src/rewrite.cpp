#include <archlld/rewrite.hpp>
#include <archlld/policy.hpp>
#include <charconv>
#include <libproof/LibProof.hpp>
#include "Algorithms/Presburger/Presburger.hpp"
extern "C" {
#include <sexp.h>
}
#include <algorithm>
#include <set>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
namespace archlld {
namespace {
namespace p=Firestone::proof;
struct Expr {std::string atom;std::vector<Expr> args;bool list=false;bool operator==(const Expr&)const=default;};
[[noreturn]] void error(const char* msg){throw std::invalid_argument(msg);}
bool whitespace(char c){return c==' '||c=='\t'||c=='\r'||c=='\n';}
bool letter(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
bool digit(char c){return c>='0'&&c<='9';}
bool name(std::string_view x){return !x.empty()&&x.size()<=128&&letter(x.front())&&std::all_of(x.begin(),x.end(),[](char c){return letter(c)||digit(c);});}
bool number(std::string_view x){if(!x.empty()&&x.front()=='-')x.remove_prefix(1);return !x.empty()&&x.size()<=128&&std::all_of(x.begin(),x.end(),digit);}
std::mutex parser_mutex;
Expr convert(const sexp_t* s,std::size_t depth,std::size_t& count){
    if(!s||depth>64||++count>4096)error("LLX expression budget");
    if(s->ty==SEXP_VALUE){if(s->aty!=SEXP_BASIC||!s->val)error("LLX basic atom required");return {s->val,{},false};}
    if(s->ty!=SEXP_LIST)error("LLX list required");
    Expr e{{},{},true};for(auto ch=s->list;ch;ch=ch->next)e.args.push_back(convert(ch,depth+1,count));return e;
}
Expr parse(std::string_view input){
    if(input.empty()||input.size()>65536)error("LLX source budget");
    // Strict lexical envelope, exactly one complete expression before handing
    // the buffer to sfsexp. Avoid quotes, binary atoms, reader macros and trailing forms.
    std::size_t depth=0,roots=0;bool atom=false;
    for(char c:input){
        if(c=='('){if(!depth&&++roots!=1)error("LLX trailing form");if(++depth>64)error("LLX depth budget");atom=false;}
        else if(c==')'){if(!depth)error("LLX unmatched close");--depth;atom=false;}
        else if(whitespace(c)){atom=false;}
        else {if(!letter(c)&&!digit(c)&&c!='?'&&c!='+'&&c!='-'&&c!='*'&&c!='.'&&c!='/'&&c!=':')error("LLX invalid character");if(!depth&&!atom&&++roots!=1)error("LLX trailing atom");atom=true;}
    }
    if(depth||roots!=1)error("LLX incomplete expression");
    std::string text(input);text+=' ';std::lock_guard lock(parser_mutex);
    std::unique_ptr<sexp_t,decltype(&destroy_sexp)> root(parse_sexp(text.data(),text.size()),destroy_sexp);
    if(!root||root->next)error("LLX sfsexp parse failure");
    std::size_t count=0;return convert(root.get(),1,count);
}
bool var(const Expr& e){return !e.list&&e.atom.starts_with('?')&&name(std::string_view(e.atom).substr(1));}
p::Term to_term(const Expr& e,bool pattern=false){
    if(!e.list){if(number(e.atom))return p::Term::number(p::Integer(e.atom));if(pattern&&var(e))return p::Term::free("pattern_"+e.atom.substr(1),p::Type::integer());if(!pattern&&name(e.atom))return p::Term::free(e.atom,p::Type::integer());error("LLX invalid expression atom");}
    if(e.args.empty()||e.args[0].list)error("LLX invalid operator");
    const auto& op=e.args[0].atom;
    if(op=="neg"&&e.args.size()==2)return p::unary(p::Op::Neg,to_term(e.args[1],pattern));
    if(e.args.size()!=3)error("LLX invalid arithmetic arity");
    p::Op kind;if(op=="+")kind=p::Op::Add;else if(op=="-")kind=p::Op::Sub;else if(op=="*")kind=p::Op::Mul;else error("LLX unsupported arithmetic operator");
    return p::binary(kind,to_term(e.args[1],pattern),to_term(e.args[2],pattern));
}
p::Judgment judgment(const Expr& a,const Expr& b,bool pattern=false){auto x=to_term(a,pattern),y=to_term(b,pattern);p::Budget budget; // Reject nonlinear expressions even if syntactically identical.
    (void)p::affine(x,budget);(void)p::affine(y,budget);return {{},p::equal(x,y)};}
std::string prove(const p::Judgment& j){auto c=p::run_tactic(Henpeck::Presburger::tactic(),p::Theory{},j);if(!c||c->claim!=j||!p::Kernel().check(p::Theory{},*c))error("LLX rule is not a proved affine equality");return p::serialize(*c);}
std::string print(const Expr& e){if(!e.list)return e.atom;std::string s="(";for(auto& a:e.args){if(s.size()>1)s+=' ';s+=print(a);}return s+")";}
std::size_t size(const Expr& e){std::size_t n=1;for(auto& a:e.args)n+=size(a);return n;}
using Bindings=std::map<std::string,Expr>;
bool match(const Expr& pattern,const Expr& e,Bindings& b){if(var(pattern)){auto [it,new_value]=b.emplace(pattern.atom,e);return new_value||it->second==e;}if(pattern.list!=e.list||pattern.atom!=e.atom||pattern.args.size()!=e.args.size())return false;for(std::size_t i=0;i<e.args.size();++i)if(!match(pattern.args[i],e.args[i],b))return false;return true;}
Expr substitute(const Expr& e,const Bindings& b,std::size_t& left){if(!left--)error("LLX replacement budget");if(var(e)){auto i=b.find(e.atom);if(i==b.end())error("LLX unbound variable");auto n=size(i->second);if(n-1>left)error("LLX replacement budget");left-=n-1;return i->second;}Expr r{e.atom,{},e.list};for(auto& a:e.args)r.args.push_back(substitute(a,b,left));return r;}
using Rule=std::pair<Expr,Expr>;
void vars(const Expr& e,std::set<std::string>& out){if(var(e))out.insert(e.atom);for(auto& a:e.args)vars(a,out);}
std::vector<Rule> bank(const Expr& e){if(!e.list||e.args.empty()||e.args[0]!=Expr{"rules",{},false}||e.args.size()>129)error("LLX expected (rules (rule pattern action) ...)");std::vector<Rule> out;
    for(std::size_t i=1;i<e.args.size();++i){auto& r=e.args[i];if(!r.list||r.args.size()!=3||r.args[0]!=Expr{"rule",{},false})error("LLX invalid rule");std::set<std::string> left,right;vars(r.args[1],left);vars(r.args[2],right);if(!std::includes(left.begin(),left.end(),right.begin(),right.end()))error("LLX unbound action variable");(void)prove(judgment(r.args[1],r.args[2],true));out.emplace_back(r.args[1],r.args[2]);}return out;
}
Expr visit(Expr e,const std::vector<Rule>& rules,std::size_t& work){if(e.list)for(std::size_t i=1;i<e.args.size();++i)e.args[i]=visit(std::move(e.args[i]),rules,work);for(auto& [a,b]:rules){if(!work--)error("LLX rewrite work budget");Bindings bindings;if(match(a,e,bindings)){auto left=std::size_t(4096);auto r=substitute(b,bindings,left);if(size(r)<size(e))return r;}}return e;}
}
RewriteResult rewrite_expression(std::string_view expression,std::string_view rule_source){auto original=parse(expression),current=original;auto rules=bank(parse(rule_source));(void)judgment(original,original);std::size_t work=100000;for(std::size_t round=0;round<64;++round){auto next=visit(current,rules,work);if(next==current)break;current=std::move(next);}auto proof=prove(judgment(original,current));return {print(current),{std::move(proof)}};}
bool verify_equivalence(std::string_view before,std::string_view after,std::string_view wire){try{auto j=judgment(parse(before),parse(after));auto cert=p::deserialize(wire);return cert.claim==j&&static_cast<bool>(p::Kernel().check(p::Theory{},cert));}catch(...){return false;}}

ext::ScriptPolicy rewrite_policy(const LinkResult& link_result,std::string_view rules_source){
    auto bank=parse(rules_source);
    auto atom=[](std::string x){return Expr{std::move(x),{},false};};
    if(!bank.list||bank.args.empty()||bank.args[0]!=atom("policies")||bank.args.size()>129)error("LLX policy bank required");
    ext::ScriptPolicy proposals;
    std::set<std::tuple<ext::Action,std::string,std::string>> seen;
    std::size_t gas=100000;
    auto action=[](std::string_view s){
        if(s=="keep")return ext::Action::keep;
        if(s=="discard")return ext::Action::discard;
        if(s=="order")return ext::Action::order;
        if(s=="align")return ext::Action::align;
        if(s=="entry")return ext::Action::entry;
        if(s=="require")return ext::Action::require;
        error("unknown LLX graph action");
    };
    auto integer_atom=[](const Expr& e){
        if(e.list)error("integer guard operand must be atom");
        std::uint64_t n=0;auto [p,ec]=std::from_chars(e.atom.data(),e.atom.data()+e.atom.size(),n);
        if(ec!=std::errc{}||p!=e.atom.data()+e.atom.size())error("invalid numeric guard");
        return n;
    };
    for(std::size_t i=1;i<bank.args.size();++i){
        auto& rule=bank.args[i];
        if(!rule.list||(rule.args.size()!=3&&rule.args.size()!=4)||rule.args[0]!=atom("rule"))error("invalid LLX graph rule");
        auto& pattern=rule.args[1];
        if(!pattern.list||pattern.args.size()!=5||pattern.args[0]!=atom("section"))error("expected (section NAME MODULE SIZE FLAGS)");
        auto& replacement=rule.args.back();
        if(!replacement.list||replacement.args.size()<2||replacement.args.size()>3||replacement.args[0].list)error("invalid LLX graph action");
        auto kind=action(replacement.args[0].atom);
        std::set<std::string> bound,used;vars(pattern,bound);vars(replacement,used);
        if(rule.args.size()==4){
            auto& guard=rule.args[2];
            if(!guard.list||guard.args.size()!=4||guard.args[0]!=atom("when")||guard.args[1].list||
               (guard.args[1].atom!="eq"&&guard.args[1].atom!="lt"&&guard.args[1].atom!="ge"))error("invalid LLX graph guard");
            vars(guard,used);
        }
        if(!std::includes(bound.begin(),bound.end(),used.begin(),used.end()))error("unbound LLX graph variable");
        for(auto& section:link_result.sections){
            if(!gas--)error("LLX graph budget");
            Expr fact{{},{atom("section"),atom(section.name),atom(section.input),atom(std::to_string(section.size)),atom(std::to_string(section.flags))},true};
            Bindings bindings;if(!match(pattern,fact,bindings))continue;
            std::size_t left=4096;
            if(rule.args.size()==4){
                auto guard=substitute(rule.args[2],bindings,left);auto& a=guard.args[2];auto& b=guard.args[3];auto& op=guard.args[1].atom;
                bool ok=op=="eq"?a==b:op=="lt"?integer_atom(a)<integer_atom(b):integer_atom(a)>=integer_atom(b);
                if(!ok)continue;
            }
            auto act=substitute(replacement,bindings,left);if(act.args[1].list||(act.args.size()==3&&act.args[2].list))error("graph action operand must be atom");
            auto target=act.args[1].atom,value=act.args.size()==3?act.args[2].atom:std::string{};
            if(seen.emplace(kind,target,value).second)proposals.push_back({kind,std::move(target),std::move(value)});
            if(proposals.size()>1024)error("LLX graph proposal budget");
        }
    }
    ext::validate(proposals);return proposals;
}
}
