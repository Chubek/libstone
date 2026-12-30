#pragma once
#include "IR.hpp"
#include <locale>
#include <sstream>
namespace Henpeck::proofgen {
// A small declarative target-language family. Its syntax is generated from
// user-supplied keyword spellings and delimiter choices, its semantics is
// the typed extraction calculus. The parser below is independent of the
// emitter and reconstructs the exact target program from actual text.
inline std::string op_name(Op op){
    switch(op){
#define HP_OP(x) case Op::x:return #x
        HP_OP(Unit);HP_OP(Bool);HP_OP(Number);HP_OP(Var);HP_OP(Let);HP_OP(Lambda);HP_OP(Apply);HP_OP(Call);
        HP_OP(Pair);HP_OP(First);HP_OP(Second);HP_OP(If);HP_OP(Prim);HP_OP(NatRec);HP_OP(Construct);
        HP_OP(Match);HP_OP(Branch);HP_OP(Fold);HP_OP(GroupFold);
#undef HP_OP
    }throw Error("invalid opcode");
}
inline std::set<std::string,std::less<>> profile_keys(){
    std::set<std::string,std::less<>> names{"program","datatypes","functions","data","constructor","function","params","param","names","args"};
    for(unsigned i=0;i<=static_cast<unsigned>(Ty::Data);++i)names.insert("T-"+type_name(static_cast<Ty>(i)));
    for(unsigned i=0;i<=static_cast<unsigned>(Op::GroupFold);++i)names.insert("E-"+op_name(static_cast<Op>(i)));
    return names;
}
struct Profile {
    std::string name{"prefix"};
    char open{'('}, close{')'};
    std::map<std::string,std::string,std::less<>> keywords;
    Profile(){for(auto& key:profile_keys())keywords.emplace(key,key);}
};
inline bool keyword_valid(std::string_view s){
    if(s.empty()||s.size()>64)return false;
    auto first=s.front();if(!((first>='A'&&first<='Z')||(first>='a'&&first<='z')||first=='_'))return false;
    for(char c:s)if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'))return false;
    return true;
}
inline void verify_profile(const Profile& p){
    require(keyword_valid(p.name),"invalid profile name");
    require((p.open=='('&&p.close==')')||(p.open=='['&&p.close==']')||(p.open=='{'&&p.close=='}'),"unsupported delimiter pair");
    auto keys=profile_keys();require(keys.size()==p.keywords.size(),"incomplete profile vocabulary");
    std::set<std::string> unique;
    for(auto& [key,kw]:p.keywords)require(keys.count(key)&&keyword_valid(kw)&&unique.insert(kw).second,"invalid or duplicate profile keyword");
}
inline Profile parse_profile(std::string_view source,Limits l={}){
    bounded(source.size()<=l.bytes&&source.size()<=65536,"profile size limit");
    Profile p;std::istringstream input{std::string(source)};std::string line;
    input.imbue(std::locale::classic());
    std::set<std::string> directives;std::size_t count=0;
    while(std::getline(input,line)){
        bounded(++count<=128,"profile line limit");
        if(auto pos=line.find('#');pos!=line.npos)line.resize(pos);
        std::istringstream words(line);words.imbue(std::locale::classic());
        std::string op,a,b,extra;
        if(!(words>>op))continue;
        if(op=="name"){require(bool(words>>a)&&!(words>>extra)&&directives.insert("name").second,"bad profile name declaration");p.name=a;}
        else if(op=="delimiters"){require(bool(words>>a)&&a.size()==2&&!(words>>extra)&&directives.insert("delimiters").second,"bad delimiters");p.open=a[0];p.close=a[1];}
        else if(op=="keyword"){require(bool(words>>a>>b)&&!(words>>extra)&&p.keywords.count(a)&&directives.insert(a).second,"bad keyword declaration");p.keywords[a]=b;}
        else throw Error("unknown profile directive: "+op);
    }
    verify_profile(p);return p;
}
inline std::string describe_profile(const Profile& p){
    verify_profile(p);std::string out="name "+p.name+"\ndelimiters "+std::string(1,p.open)+std::string(1,p.close)+"\n";
    for(auto& [key,value]:p.keywords)out+="keyword "+key+" "+value+"\n";
    return out;
}
namespace profile_detail {
class Printer {
    const Profile& p_;
    std::string out_;
    Limits limits_;
    Budget budget_;
    void put(std::string_view s){budget_.tick();bounded(s.size()<=limits_.bytes-out_.size(),"profile source byte limit");out_.append(s);}
    void begin(std::string_view key){put(std::string(1,p_.open));put(p_.keywords.at(std::string(key)));}
    void end(){put(std::string(1,p_.close));}
    void space(){put(" ");}
    void quoted(std::string_view s){
        space();put("\"");for(unsigned char c:s){
            if(c=='"'||c=='\\'){put("\\");put(std::string(1,static_cast<char>(c)));}
            else if(c=='\n')put("\\n");else if(c=='\r')put("\\r");else if(c=='\t')put("\\t");
            else {require(c>=32&&c!=127,"unsupported control byte in profile literal");put(std::string(1,static_cast<char>(c)));}
        }put("\"");
    }
    void type(const Type& t){
        space();begin("T-"+type_name(t.kind));quoted(t.name);for(auto& a:t.args)type(a);end();
    }
    void expr(const Expr& e){
        space();begin("E-"+op_name(e.op));type(e.type);quoted(e.text);
        space();begin("names");for(auto& n:e.names)quoted(n);end();
        space();begin("args");for(auto& k:e.kids)expr(k);end();end();
    }
public:
    Printer(const Profile& p,Limits l):p_(p),limits_(l),budget_(l){}
    std::string render(const Program& p){
        begin("program");quoted(p.entry);space();begin("datatypes");
        for(auto& d:p.data){space();begin("data");quoted(d.name);for(auto& c:d.constructors){space();begin("constructor");quoted(c.name);for(auto& f:c.fields)type(f);end();}end();}end();
        space();begin("functions");for(auto& f:p.functions){space();begin("function");quoted(f.name);space();begin("params");for(auto& a:f.params){space();begin("param");quoted(a.name);type(a.type);end();}end();type(f.result);expr(f.body);end();}end();end();put("\n");return std::move(out_);
    }
};
class Parser {
    const Profile& p_;
    std::string_view text_;
    Budget budget_;
    std::size_t cursor_{},nodes_{};
    std::map<std::string,std::string,std::less<>> reverse_;
    void ws(){while(cursor_<text_.size()&&(text_[cursor_]==' '||text_[cursor_]=='\n'||text_[cursor_]=='\r'||text_[cursor_]=='\t'))++cursor_;}
    bool next(char c){ws();return cursor_<text_.size()&&text_[cursor_]==c;}
    void expect(char c){require(next(c),"profile syntax: unexpected delimiter");++cursor_;}
    std::string token(){ws();auto start=cursor_;while(cursor_<text_.size()){
        char c=text_[cursor_];if(c==p_.open||c==p_.close||c==' '||c=='\n'||c=='\r'||c=='\t'||c=='"')break;++cursor_;}
        require(cursor_>start&&cursor_-start<=64,"profile syntax: expected keyword");
        auto it=reverse_.find(text_.substr(start,cursor_-start));
        require(it!=reverse_.end(),"profile syntax: unknown keyword");return it->second;
    }
    std::string open(std::size_t depth){budget_.tick();budget_.depth(depth);bounded(++nodes_<=budget_.limits().nodes&&depth<=512,"profile syntax limit");expect(p_.open);return token();}
    void open(std::string_view key,std::size_t depth){require(open(depth)==key,"profile syntax: unexpected form");}
    bool done(){return next(p_.close);}
    void end(){expect(p_.close);}
    std::string quoted(){
        budget_.tick();expect('"');std::string out;
        while(cursor_<text_.size()){
            unsigned char c=text_[cursor_++];if(c=='"')return out;
            if(c=='\\'){require(cursor_<text_.size(),"truncated profile escape");c=text_[cursor_++];if(c=='n')c='\n';else if(c=='r')c='\r';else if(c=='t')c='\t';else require(c=='"'||c=='\\',"unknown profile escape");}
            else require(c>=32&&c!=127,"unescaped profile control byte");
            out+=static_cast<char>(c);
        }throw Error("unterminated profile literal");
    }
    Type type(std::size_t d){
        auto tag=open(d);Type t;bool found=false;
        for(unsigned i=0;i<=static_cast<unsigned>(Ty::Data);++i)if(tag=="T-"+type_name(static_cast<Ty>(i))){t.kind=static_cast<Ty>(i);found=true;break;}
        require(found,"expected target type");t.name=quoted();while(!done())t.args.push_back(type(d+1));end();return t;
    }
    Expr expr(std::size_t d){
        auto tag=open(d);Expr e;bool found=false;
        for(unsigned i=0;i<=static_cast<unsigned>(Op::GroupFold);++i)if(tag=="E-"+op_name(static_cast<Op>(i))){e.op=static_cast<Op>(i);found=true;break;}
        require(found,"expected target expression");e.type=type(d+1);e.text=quoted();
        open("names",d+1);while(!done()){bounded(e.names.size()<budget_.limits().nodes,"profile name count limit");e.names.push_back(quoted());}end();
        open("args",d+1);while(!done())e.kids.push_back(expr(d+2));end();end();return e;
    }
public:
    Parser(const Profile& p,std::string_view text,Limits l):p_(p),text_(text),budget_(l){
        bounded(text.size()<=l.bytes,"target source byte limit");for(auto& [k,v]:p.keywords)reverse_.emplace(v,k);
    }
    Program parse(){
        Program out;open("program",0);out.entry=quoted();open("datatypes",1);
        while(!done()){
            Datatype d;open("data",2);d.name=quoted();
            while(!done()){Constructor c;open("constructor",3);c.name=quoted();while(!done())c.fields.push_back(type(4));end();d.constructors.push_back(std::move(c));}
            end();out.data.push_back(std::move(d));
        }end();
        open("functions",1);while(!done()){
            Function f;open("function",2);f.name=quoted();open("params",3);
            while(!done()){open("param",4);auto name=quoted();f.params.push_back({std::move(name),type(5)});end();}
            end();f.result=type(3);f.body=expr(3);end();out.functions.push_back(std::move(f));
        }end();end();ws();require(cursor_==text_.size(),"trailing profile syntax");return out;
    }
};
}
inline std::string emit_profile(const Program& p,const Profile& profile,Limits l={}){
    verify_profile(profile);verify(p,l);return profile_detail::Printer(profile,l).render(p);
}
inline Program parse_profile_program(std::string_view source,const Profile& profile,Limits l={}){
    verify_profile(profile);auto p=profile_detail::Parser(profile,source,l).parse();verify(p,l);return p;
}
inline bool replay_profile(const Program& p,std::string_view source,const Profile& profile,Limits l={}){
    try{return parse_profile_program(source,profile,l)==p&&emit_profile(p,profile,l)==source;}
    catch(const std::exception&){return false;}
}
inline Value evaluate_profile(std::string_view source,const Profile& profile,const std::vector<Value>& args={},Limits l={}){
    return evaluate(parse_profile_program(source,profile,l),args,l);
}
}
