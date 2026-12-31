#include <asdl/rewrite.hpp>
extern "C" {
#include "sexp.h"
}
#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>

namespace asdl::rewrite {
namespace {
constexpr std::size_t max_bytes=8*1024*1024;
void require(bool ok, const char* message) {
    if (!ok) throw std::invalid_argument(message);
}
bool whitespace(unsigned char c) { return c==' ' || c=='\n' || c=='\r' || c=='\t'; }
bool atom_char(unsigned char c) {
    return c>=33 && c<=126 && c!='(' && c!=')' && c!='"' && c!='\'' && c!=';' && c!='\\';
}
void validate_limits(Limits l) {
    require(l.nodes && l.nodes<=1000000 && l.depth && l.depth<=256 &&
            l.steps && l.steps<=10000000 && l.rounds && l.rounds<=1000, "invalid rewrite limits");
}
// Preflight bounds and one complete root before entering the vendored parser.
void preflight(std::string_view s, Limits l) {
    require(s.size()<=max_bytes,"S-expression byte limit exceeded");
    std::size_t depth=0, nodes=0, roots=0;
    for (std::size_t i=0;i<s.size();) {
        auto c=static_cast<unsigned char>(s[i]);
        if (whitespace(c)) {++i;continue;}
        if (c==')') {require(depth>0,"unexpected closing parenthesis");--depth;++i;continue;}
        if(depth==0) require(++roots==1,"expected one S-expression");
        require(++nodes<=l.nodes,"S-expression node limit exceeded");
        if(c=='(') {require(++depth<=l.depth,"S-expression depth limit exceeded");++i;}
        else {
            require(depth<l.depth,"S-expression depth limit exceeded");
            require(atom_char(c),"unsupported S-expression character");
            while(i<s.size() && atom_char(static_cast<unsigned char>(s[i]))) ++i;
        }
    }
    require(depth==0 && roots==1,"incomplete or empty S-expression");
}
std::mutex parser_mutex;
Term convert(const sexp_t* s) {
    if (s->ty==SEXP_VALUE) {
        require(s->aty==SEXP_BASIC && s->val,"unsupported S-expression atom");
        return {s->val,{},false};
    }
    require(s->ty==SEXP_LIST,"invalid S-expression");
    Term r{"",{},true};
    for(auto* c=s->list;c;c=c->next) r.children.push_back(convert(c));
    return r;
}
void render(const Term& t, std::string& out, Limits l, std::size_t depth, std::size_t& count) {
    require(depth<=l.depth && ++count<=l.nodes,"term complexity limit exceeded");
    if(t.list) {
        require(t.atom.empty(),"list cannot have atom");
        out+='(';
        for(std::size_t i=0;i<t.children.size();++i) {
            if(i) out+=' ';
            render(t.children[i],out,l,depth+1,count);
        }
        out+=')';
    } else {
        require(t.children.empty() && !t.atom.empty() &&
            std::all_of(t.atom.begin(),t.atom.end(),[](unsigned char c){return atom_char(c);}),"invalid term atom");
        require(t.atom.size()<=max_bytes-out.size(),"term byte limit exceeded");
        out+=t.atom;
    }
    require(out.size()<=max_bytes,"term byte limit exceeded");
}
bool variable(const Term& t) {return !t.list && t.atom.size()>1 && t.atom[0]=='?';}
using Binding=std::map<std::string,const Term*>;
void charge(std::size_t& work, Limits l) {
    if(++work>l.steps) throw std::runtime_error("pattern rewrite work limit exceeded");
}
bool match(const Term& p,const Term& t,Binding& env,std::size_t& work,Limits l) {
    charge(work,l);
    if(variable(p)) {
        auto [i,added]=env.emplace(p.atom,&t);
        return added || *i->second==t;
    }
    if(p.list!=t.list || p.atom!=t.atom || p.children.size()!=t.children.size()) return false;
    for(std::size_t i=0;i<p.children.size();++i)
        if(!match(p.children[i],t.children[i],env,work,l)) return false;
    return true;
}
void collect(const Term& t,std::set<std::string>& vars,std::size_t& total,Limits l) {
    require(++total<=l.nodes,"pattern rule bank node limit exceeded");
    if(variable(t)) vars.insert(t.atom);
    for(const auto& child:t.children) collect(child,vars,total,l);
}
Term clone_bounded(const Term& t,std::size_t& work,Limits l,std::size_t depth,std::size_t& count,std::size_t& bytes) {
    charge(work,l);
    require(depth<=l.depth && ++count<=l.nodes,"pattern expansion complexity limit");
    require(t.atom.size()+2<=max_bytes-bytes,"pattern expansion byte limit");
    bytes+=t.atom.size()+2;
    Term r{t.atom,{},t.list};
    for(const auto& c:t.children) r.children.push_back(clone_bounded(c,work,l,depth+1,count,bytes));
    return r;
}
Term substitute(const Term& t,const Binding& env,std::size_t& work,Limits l,std::size_t depth,std::size_t& count,std::size_t& bytes) {
    charge(work,l);
    if(variable(t)) return clone_bounded(*env.at(t.atom),work,l,depth,count,bytes);
    require(depth<=l.depth && ++count<=l.nodes,"pattern expansion complexity limit");
    require(t.atom.size()+2<=max_bytes-bytes,"pattern expansion byte limit");
    bytes+=t.atom.size()+2;
    Term r{t.atom,{},t.list};
    for(const auto& c:t.children) r.children.push_back(substitute(c,env,work,l,depth+1,count,bytes));
    return r;
}
Term pass(const Term& t,const std::vector<Rule>& rs,std::size_t& work,Limits l) {
    charge(work,l);
    Term r{t.atom,{},t.list};
    for(const auto& c:t.children) r.children.push_back(pass(c,rs,work,l));
    (void)print(r,l);
    for(const auto& rule:rs) {
        Binding env;
        if(match(rule.pattern,r,env,work,l)) {
            std::size_t count=0,bytes=0;
            return substitute(rule.replacement,env,work,l,1,count,bytes);
        }
    }
    return r;
}
}
Term parse(std::string_view text,Limits limits) {
    validate_limits(limits);preflight(text,limits);
    // Appended delimiter also terminates a root atom.
    std::string input(text);input+=' ';
    std::lock_guard lock(parser_mutex);
    reset_sexp_errno();
    struct Cleanup { ~Cleanup(){sexp_cleanup();} } cleanup;
    std::unique_ptr<sexp_t,decltype(&destroy_sexp)> root(parse_sexp(input.data(),input.size()),destroy_sexp);
    require(root!=nullptr && root->next==nullptr,"sfsexp rejected expression");
    return convert(root.get());
}
std::string print(const Term& term,Limits limits) {
    validate_limits(limits);
    std::string out;std::size_t count=0;render(term,out,limits,1,count);return out;
}
std::vector<Rule> rules(std::string_view text,Limits limits) {
    auto root=parse(text,limits);
    require(root.list && !root.children.empty() && root.children[0]==Term{"rules",{},false},"expected (rules ...)");
    std::vector<Rule> out;
    for(std::size_t i=1;i<root.children.size();++i) {
        const auto& t=root.children[i];
        require(t.list && t.children.size()==3 && t.children[0]==Term{"rule",{},false},"expected (rule PATTERN ACTION)");
        out.push_back({t.children[1],t.children[2]});
    }
    return out;
}
Term pattern(const Term& root,const std::vector<Rule>& rs,Limits limits) {
    (void)print(root,limits);
    std::size_t total=0;
    for(const auto& r:rs) {
        (void)print(r.pattern,limits);(void)print(r.replacement,limits);
        std::set<std::string> a,b;collect(r.pattern,a,total,limits);collect(r.replacement,b,total,limits);
        require(std::includes(a.begin(),a.end(),b.begin(),b.end()),"unbound action variable");
    }
    std::size_t work=0;
    Term current=root;
    // One deterministic bottom-up pass per round; stop at structural fixpoint.
    for(std::size_t round=0;round<limits.rounds;++round) {
        auto next=pass(current,rs,work,limits);
        (void)print(next,limits);
        if(next==current) return current;
        current=std::move(next);
    }
    throw std::runtime_error("pattern rewrite round limit exceeded");
}
}
