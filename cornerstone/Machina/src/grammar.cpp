#include "internal.hpp"
#include <algorithm>
#include <charconv>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
namespace machina {
std::string read_file(const std::filesystem::path& p) {
    std::ifstream in(p,std::ios::binary);
    if(!in)throw Diagnostic("cannot open "+p.string());
    std::ostringstream s;s<<in.rdbuf();if(in.bad())throw Diagnostic("read failed: "+p.string());return s.str();
}
Word number(const std::string& s) {
    Word x{}; auto p=s.data(),end=p+s.size(); int base=10;
    if(s.size()>2 && s[0]=='0'&&(s[1]=='x'||s[1]=='X')){p+=2;base=16;}
    auto r=std::from_chars(p,end,x,base);
    if(r.ec!=std::errc{}||r.ptr!=end)throw Diagnostic("invalid 64-bit integer: "+s);
    return x;
}
std::vector<Token> lex(const std::string& s){
    std::vector<Token> out;std::size_t i=0;
    auto word=[](unsigned char c){return std::isalpha(c)||c=='_';};
    while(i<s.size()){
        unsigned char c=s[i]; if(std::isspace(c)){++i;continue;}
        if(c=='#'||(c=='/'&&i+1<s.size()&&s[i+1]=='/')){while(i<s.size()&&s[i]!='\n')++i;continue;}
        auto a=i;
        if(word(c)){++i;while(i<s.size()&&(word(s[i])||std::isdigit(static_cast<unsigned char>(s[i]))))++i;out.push_back({s.substr(a,i-a),a,Token::Word});}
        else if(std::isdigit(c)){++i;while(i<s.size()&&std::isalnum(static_cast<unsigned char>(s[i])))++i;out.push_back({s.substr(a,i-a),a,Token::Number});}
        else if(c=='"'||c=='\''){
            char q=s[i++];std::string str;bool done=false;
            while(i<s.size()){char d=s[i++];if(d==q){done=true;break;}if(d=='\\'){if(i==s.size())break;d=s[i++];if(d=='n')d='\n';else if(d=='t')d='\t';else if(d=='r')d='\r';}str+=d;}
            if(!done)throw Diagnostic("unterminated string at byte "+std::to_string(a));
            out.push_back({str,a,Token::String});
        }else{
            ++i;
            if(i<s.size()){std::string two=s.substr(a,2);if(two=="->"||two=="=="||two=="!="||two=="<="||two==">="||two=="&&"||two=="||"||two=="<<"||two==">>"||two==":=")++i;}
            out.push_back({s.substr(a,i-a),a,Token::Symbol});
        }
    }
    out.push_back({"",s.size(),Token::End});return out;
}
namespace {
using detail::Reader; using detail::ensure;
Pattern choice(Reader&);
Pattern primary(Reader& r){
    Pattern p;
    if(r.eat("(")){p=choice(r);r.need(")");}
    else if(r.eat(".")){p={Pattern::Reference,".",{}};}
    else if(r.cur().kind==Token::String){p={Pattern::Literal,r.literal(),{}};}
    else p={Pattern::Reference,r.ident(),{}};
    if(r.eat("*"))p={Pattern::ZeroMore,"",{std::move(p)}};
    else if(r.eat("+"))p={Pattern::OneMore,"",{std::move(p)}};
    else if(r.eat("?"))p={Pattern::Optional,"",{std::move(p)}};
    return p;
}
Pattern seq(Reader& r){
    Pattern p{Pattern::Sequence,"",{}};
    while(!r.end()&&!r.at(";")&&!r.at("|")&&!r.at("/")&&!r.at(")"))p.parts.push_back(primary(r));
    return p;
}
Pattern choice(Reader& r){
    Pattern p{Pattern::Choice,"",{seq(r)}};
    while(r.eat("|")||r.eat("/"))p.parts.push_back(seq(r));
    return p.parts.size()==1?std::move(p.parts[0]):std::move(p);
}
bool builtin(const std::string& n){return n=="INT"||n=="IDENT"||n=="STRING"||n=="EOF"||n==".";}
void references(const Pattern& p,const std::unordered_map<std::string,Pattern>& rules){
    if(p.kind==Pattern::Reference&&!builtin(p.text))ensure(rules.count(p.text),"undefined grammar rule "+p.text);
    for(auto& q:p.parts)references(q,rules);
}
bool nullable(const Pattern& p,const std::set<std::string>& n){
    switch(p.kind){
        case Pattern::Literal:return false;
        case Pattern::Reference:return p.text=="EOF"||n.count(p.text);
        case Pattern::ZeroMore:case Pattern::Optional:return true;
        case Pattern::OneMore:return nullable(p.parts[0],n);
        case Pattern::Sequence:return std::all_of(p.parts.begin(),p.parts.end(),[&](auto& q){return nullable(q,n);});
        case Pattern::Choice:return std::any_of(p.parts.begin(),p.parts.end(),[&](auto& q){return nullable(q,n);});
    }return false;
}
void check_repeat(const Pattern& p,const std::set<std::string>& n){
    if(p.kind==Pattern::ZeroMore||p.kind==Pattern::OneMore)ensure(!nullable(p.parts[0],n),"nullable grammar repetition");
    for(auto& q:p.parts)check_repeat(q,n);
}
void leading(const Pattern& p,const std::set<std::string>& n,std::set<std::string>& refs){
    switch(p.kind){
        case Pattern::Reference:if(!builtin(p.text))refs.insert(p.text);break;
        case Pattern::Literal:break;
        case Pattern::Sequence:for(auto& x:p.parts){leading(x,n,refs);if(!nullable(x,n))break;}break;
        default:for(auto& x:p.parts)leading(x,n,refs);
    }
}
struct Parser {
    const Grammar& g;std::vector<Token> t;std::size_t pos{},remaining,far{},depth{};std::set<std::string> expected;
    void miss(const std::string& s){if(pos>far){far=pos;expected.clear();}if(pos==far)expected.insert(s);}
    bool match(const Pattern& p,std::vector<Node>& out){
        if(!remaining)throw Diagnostic("grammar work limit exceeded");
        --remaining; if(++depth>512)throw Diagnostic("grammar recursion limit exceeded");
        struct Guard{std::size_t& n;~Guard(){--n;}} guard{depth};
        auto start=pos,n=out.size();bool ok=false;
        switch(p.kind){
        case Pattern::Literal:
            if(t[pos].kind!=Token::End&&t[pos].kind!=Token::String&&t[pos].text==p.text){++pos;ok=true;}else miss("'"+p.text+"'");break;
        case Pattern::Reference:
            if(builtin(p.text)){
                if(p.text=="EOF"){ok=t[pos].kind==Token::End;}
                else if(p.text=="."){
                    ok=t[pos].kind!=Token::End;
                    if(ok)++pos;
                }
                else {auto k=p.text=="INT"?Token::Number:p.text=="IDENT"?Token::Word:Token::String;ok=t[pos].kind==k;
                    if(ok){out.push_back({p.text,t[pos].text,{},t[pos].offset});++pos;}}
                if(!ok)miss(p.text);
            }else{
                Node node{p.text,"",{},t[pos].offset};
                ok=match(g.rules().at(p.text),node.children);if(ok)out.push_back(std::move(node));
            }break;
        case Pattern::Sequence:ok=true;for(auto& q:p.parts)if(!match(q,out)){ok=false;break;}break;
        case Pattern::Choice:for(auto& q:p.parts)if(match(q,out)){ok=true;break;}break;
        case Pattern::Optional:match(p.parts[0],out);ok=true;break;
        case Pattern::ZeroMore:case Pattern::OneMore:{
            std::size_t k=0;while(true){auto old=pos;if(!match(p.parts[0],out))break;if(pos==old)throw Diagnostic("non-progressing repetition");++k;}
            ok=p.kind==Pattern::ZeroMore||k>0;break;}
        }
        if(!ok){pos=start;out.resize(n);}return ok;
    }
};
}
Grammar Grammar::parse(const std::string& src){
    Reader r(src); Grammar g;
    while(!r.end()){
        auto id=r.ident();
        if(id=="start"&&!r.at("=")){g.start_=r.ident();r.need(";");continue;}
        ensure(!builtin(id),"reserved grammar rule "+id);r.need("=");
        auto p=choice(r);r.need(";");if(g.start_.empty())g.start_=id;
        ensure(g.rules_.emplace(id,std::move(p)).second,"duplicate grammar rule "+id);
    }
    ensure(g.rules_.count(g.start_),"missing start grammar rule");
    for(auto& [id,p]:g.rules_)references(p,g.rules_);
    std::set<std::string> n;
    bool changed=true;while(changed){changed=false;for(auto& [id,p]:g.rules_)if(nullable(p,n))changed|=n.insert(id).second;}
    std::unordered_map<std::string,std::set<std::string>> edges;
    for(auto& [id,p]:g.rules_){check_repeat(p,n);leading(p,n,edges[id]);}
    std::set<std::string> visiting,done;
    std::function<void(const std::string&)> visit=[&](const std::string& id){
        if(done.count(id))return;
        ensure(visiting.insert(id).second,"left-recursive grammar: "+id);
        for(auto& q:edges[id])visit(q);
        visiting.erase(id);done.insert(id);
    };for(auto& [id,p]:g.rules_)visit(id);
    return g;
}
Node Grammar::parse_source(const std::string& source,std::size_t limit)const{
    const auto entry=rules_.find(start_);
    ensure(entry!=rules_.end(),"missing start grammar rule");
    Parser p{*this,lex(source),0,limit,0,0,{}};Node n{start_,"",{},0};
    if(p.match(entry->second,n.children)){
        if(p.t[p.pos].kind==Token::End)return n;
        p.miss("EOF");
    }
    std::string msg="syntax error at byte "+std::to_string(p.t[p.far].offset)+": expected";
    for(auto& e:p.expected)msg+=" "+e;
    throw Diagnostic(msg);
}
void print_ast(const Node& n,std::ostream& out,unsigned indent){
    out<<std::string(indent,' ')<<n.rule;if(!n.text.empty())out<<": "<<n.text;out<<'\n';
    for(auto& x:n.children)print_ast(x,out,indent+2);
}
}
