#include <archlld/extensions.hpp>
#include <charconv>
#include <memory>
#include <set>
#include <stdexcept>
#ifdef ARCHLLD_WITH_EXTENS1BL
#include <extens1bl.h>
#endif
namespace archlld::ext {
namespace {
void require(bool ok,const char* msg) {if(!ok)throw std::invalid_argument(msg);}
void check_limits(Limits l) {
    require(l.proposals && l.proposals<=100000 && l.steps && l.steps<=10000000 && l.bytes && l.bytes<=64u*1024u*1024u,"invalid extension limits");
}
void bounded(std::size_t& total,std::size_t n,Limits l) {
    require(n<=l.bytes-total,"extension byte limit");total+=n;
}
void text(std::string_view s) {require(!s.empty() && s.find('\0')==s.npos,"invalid empty/binary name");}
std::uint64_t number(std::string_view s) {
    int base=10;if(s.starts_with("0x")||s.starts_with("0X")){base=16;s.remove_prefix(2);}
    std::uint64_t n=0;auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),n,base);
    require(!s.empty() && e==std::errc{} && p==s.data()+s.size(),"invalid integer");
    return n;
}
void check_facts(const Facts& facts,Limits l) {
    check_limits(l);require(facts.size()<=l.steps,"facts count limit");std::size_t total=0;
    for(const auto& [k,v]:facts){text(k);bounded(total,k.size(),l);bounded(total,v.size(),l);}
}
#ifdef ARCHLLD_WITH_EXTENS1BL
Action action(std::string_view s) {
    if(s=="keep")return Action::keep;
    if(s=="discard")return Action::discard;
    if(s=="order")return Action::order;
    if(s=="align")return Action::align;
    if(s=="entry")return Action::entry;
    if(s=="define")return Action::define;
    if(s=="require")return Action::require;
    throw std::invalid_argument("unknown extension action");
}
ex1_language language_id(std::string_view s) {
    if(s=="ccamr"||s=="lua")return EX1_CCAMR;
    if(s=="lazuli"||s=="ruby")return EX1_LAZULI;
    if(s=="xtl"||s=="tcl")return EX1_XTL;
    if(s=="tilly")return EX1_TILLY;
    if(s=="mull")return EX1_MULL;
    throw std::invalid_argument("unknown script language");
}
struct Context {
    const Facts& facts;Limits limits;ScriptPolicy proposals;std::size_t steps=0,bytes=0;bool failed=false;
    void step(){require(!failed && steps<limits.steps,"extension callback limit");++steps;}
    std::string_view read(const ex1_value& v){require(v.type==EX1_STRING,"string required");bounded(bytes,v.as.string.size,limits);return {v.as.string.data?v.as.string.data:"",v.as.string.size};}
};
template<class F> void cb(ex1_call* c,void* u,F f) noexcept {
    auto& x=*static_cast<Context*>(u);
    try{x.step();if(f(x)!=EX1_OK)x.failed=true;}
    catch(const std::exception& e){x.failed=true;ex1_fail(c,e.what());}
    catch(...){x.failed=true;ex1_fail(c,"native callback failure");}
}
ex1_value string_value(std::string_view s){ex1_value v{};v.type=EX1_STRING;v.as.string={s.data(),s.size()};return v;}
ex1_value boolean(bool b){ex1_value v{};v.type=EX1_BOOL;v.as.boolean=b;return v;}
void get(ex1_call* c,void* u,const ex1_value* a,std::size_t n){
    cb(c,u,[&](Context& x){require(n==1,"expected fact name");auto k=x.read(a[0]);auto it=x.facts.find(std::string(k));require(it!=x.facts.end(),"unknown fact");bounded(x.bytes,it->second.size(),x.limits);auto v=string_value(it->second);return ex1_return(c,&v);});
}
void has(ex1_call* c,void* u,const ex1_value* a,std::size_t n){
    cb(c,u,[&](Context& x){require(n==1,"expected fact name");auto v=boolean(x.facts.contains(std::string(x.read(a[0]))));return ex1_return(c,&v);});
}
void keys(ex1_call* c,void* u,const ex1_tree*,std::size_t n){
    cb(c,u,[&](Context& x){
        require(n==0 && x.facts.size()<=4095,"fact catalog exceeds transport limit");
        std::vector<ex1_tree> entries;entries.reserve(x.facts.size());
        for(const auto& [key,value]:x.facts){
            (void)value;bounded(x.bytes,key.size(),x.limits);
            ex1_tree item{};item.value=string_value(key);entries.push_back(item);
        }
        ex1_tree result{};result.value.type=EX1_LIST;result.count=entries.size();result.items=entries.data();
        return ex1_return_tree(c,&result);
    });
}
void propose(ex1_call* c,void* u,const ex1_value* a,std::size_t n){
    cb(c,u,[&](Context& x){require(n==3 && x.proposals.size()<x.limits.proposals,"proposal count/arity limit");auto kind=action(x.read(a[0]));auto target=std::string(x.read(a[1]));auto value=std::string(x.read(a[2]));x.proposals.push_back({kind,std::move(target),std::move(value)});validate(x.proposals,x.limits);auto v=boolean(true);return ex1_return(c,&v);});
}
void status(ex1_status s,const char* message){if(s!=EX1_OK)throw std::runtime_error(std::string(ex1_status_name(s))+": "+message);}
#endif
}
void validate(const ScriptPolicy& proposals,Limits l) {
    check_limits(l);require(proposals.size()<=l.proposals,"proposal count limit");
    std::set<std::pair<Action,std::string>> seen;std::set<std::string> kept,discarded;bool entry=false;std::size_t total=0;
    for(const auto& p:proposals){
        text(p.target);require(p.value.find('\0')==p.value.npos,"invalid proposal value");
        bounded(total,p.target.size(),l);bounded(total,p.value.size(),l);
        require(seen.emplace(p.action,p.target).second,"duplicate proposal");
        switch(p.action){
        case Action::keep:require(p.value.empty() && !discarded.contains(p.target),"conflicting keep");kept.insert(p.target);break;
        case Action::discard:require(p.value.empty() && !kept.contains(p.target),"conflicting discard");discarded.insert(p.target);break;
        case Action::order:(void)number(p.value);break;
        case Action::align:{auto v=number(p.value);require(v && !(v&(v-1)),"alignment must be a power of two");break;}
        case Action::entry:require(!entry && p.value.empty(),"multiple entries or nonempty entry value");entry=true;break;
        case Action::define:(void)number(p.value);break;
        case Action::require:require(p.value.empty(),"require value must be empty");break;
        default:throw std::invalid_argument("invalid proposal action");
        }
    }
}
bool script_available(std::string_view name) {
#ifdef ARCHLLD_WITH_EXTENS1BL
    return ex1_available(language_id(name));
#else
    (void)name;return false;
#endif
}
ScriptPolicy run_script(std::string_view name,std::string_view source,const Facts& facts,Limits l) {
    check_facts(facts,l);require(!source.empty() && source.size()<=l.bytes && source.find('\0')==source.npos,"invalid script source");
#ifdef ARCHLLD_WITH_EXTENS1BL
    auto lang=language_id(name);require(ex1_available(lang),"script interpreter unavailable");
    Context ctx{facts,l,{},0,0,false};
    std::unique_ptr<ex1_registry,decltype(&ex1_registry_free)> r(ex1_registry_new(),ex1_registry_free);
    if(!r)throw std::bad_alloc();
    static constexpr ex1_type one[]={EX1_STRING},three[]={EX1_STRING,EX1_STRING,EX1_STRING};
    const ex1_function functions[]={{"archlld.fact",one,1,EX1_STRING,get,&ctx},{"archlld.has",one,1,EX1_BOOL,has,&ctx},{"archlld.propose",three,3,EX1_BOOL,propose,&ctx}};
    for(const auto& f:functions){auto s=ex1_register(r.get(),&f);status(s,ex1_registry_error(r.get()));}
    const ex1_tree_function catalogue={"archlld.keys","()->list<string>",keys,&ctx};
    auto reg=ex1_register_tree(r.get(),&catalogue);status(reg,ex1_registry_error(r.get()));
    ex1_session* ptr=nullptr;status(ex1_open(r.get(),lang,&ptr),"extension session open");
    std::unique_ptr<ex1_session,decltype(&ex1_close)> session(ptr,ex1_close);
    ex1_value out{};auto s=ex1_eval(session.get(),source.data(),source.size(),&out);status(s,ex1_error(session.get()));
    require(!ctx.failed,"script had failed native callback");
    validate(ctx.proposals,l);return std::move(ctx.proposals);
#else
    (void)name;throw std::runtime_error("ArchLLD built without Extens1bl");
#endif
}
void Registry::add(std::string name,Policy fn) {
    text(name);require(bool(fn),"empty extension policy");require(policies_.emplace(std::move(name),std::move(fn)).second,"duplicate extension policy");
}
void Registry::add_filter(std::string name,Filter fn) {
    text(name);require(bool(fn),"empty extension filter");require(filters_.emplace(std::move(name),std::move(fn)).second,"duplicate extension filter");
}
ScriptPolicy Registry::evaluate(std::string_view name,const Facts& f,Limits l) const {
    check_facts(f,l);auto it=policies_.find(name);require(it!=policies_.end(),"unknown extension policy");
    auto p=it->second(f);validate(p,l);return p;
}
std::optional<BinaryInput> Registry::filter(std::string_view name,const BinaryInput& input,Limits l) const {
    check_limits(l);text(input.name);require(input.name.size()<=l.bytes && input.bytes.size()<=l.bytes-input.name.size(),"binary filter input byte limit");
    auto it=filters_.find(name);require(it!=filters_.end(),"unknown extension filter");
    auto result=it->second(input);
    if(result){text(result->name);require(result->name.size()<=l.bytes && result->bytes.size()<=l.bytes-result->name.size(),"binary filter output byte limit");}
    return result;
}
namespace {
class Parser {
    std::string_view src;Limits limits;std::size_t pos=0,steps=0;
    static bool space(char c){return c==' '||c=='\t'||c=='\r'||c=='\n';}
    static bool punct(char c){return c=='('||c==')'||c=='{'||c=='}'||c==':'||c==';'||c==',';}
    void skip(){
        while(pos<src.size()){
            if(space(src[pos])){++pos;continue;}
            if(src.substr(pos).starts_with("/*")){auto end=src.find("*/",pos+2);require(end!=src.npos,"unterminated LD comment");pos=end+2;continue;}
            break;
        }
    }
    std::string token(){
        skip();require(++steps<=limits.steps,"LD script token budget");if(pos==src.size())return {};
        auto c=src[pos];if(punct(c)){++pos;return std::string(1,c);}
        if(c=='"'){
            auto start=++pos;while(pos<src.size() && src[pos]!='"'){require(src[pos]!='\\' && src[pos]!='\n',"unsupported quoted path escape");++pos;}
            require(pos<src.size() && pos!=start,"unterminated/empty quoted path");auto s=std::string(src.substr(start,pos-start));++pos;return s;
        }
        auto start=pos;
        while(pos<src.size() && !space(src[pos]) && !punct(src[pos]) && !src.substr(pos).starts_with("/*")){
            auto d=static_cast<unsigned char>(src[pos]);require(d>=33 && d<127 && d!='"' && d!='=' && d!='+' && d!='&' && d!='|' && d!='<' && d!='>' && d!='!',"unsupported LD script character");++pos;
        }
        require(pos>start,"invalid LD script token");return std::string(src.substr(start,pos-start));
    }
    std::string current;
    void next(){current=token();}
    bool eat(std::string_view t){if(current!=t)return false;next();return true;}
    void expect(std::string_view t){require(eat(t),"unexpected LD script token");}
    std::string word(){require(!current.empty() && !(current.size()==1 && punct(current[0])),"expected LD name");auto r=current;next();return r;}
    void optional_end(){while(eat(";")){}}
    void patterns(OutputSection& out,bool keep){
        auto file=word();expect("(");require(current!=")","empty input section pattern");
        do{out.patterns.push_back({file,word(),keep});require(out.patterns.size()<=limits.proposals,"LD pattern limit");(void)eat(",");}while(current!=")");
        expect(")");
    }
public:
    Parser(std::string_view s,Limits l):src(s),limits(l){next();}
    LdScript run(){
        LdScript result;std::set<std::string> names;
        while(!current.empty()){
            if(eat("ENTRY")){require(!result.entry,"duplicate ENTRY");expect("(");result.entry=word();expect(")");}
            else if(eat("INPUT")){expect("(");while(current!=")"){result.inputs.push_back(word());require(result.inputs.size()<=limits.proposals,"LD input limit");(void)eat(",");}expect(")");}
            else if(eat("SECTIONS")){
                expect("{");
                while(current!="}"){
                    OutputSection out{word(),{},{}};
                    require(out.name.starts_with(".") || out.name=="/DISCARD/","unsupported output section");
                    require(names.insert(out.name).second,"duplicate output section");
                    if(current!=":")out.address=number(word());
                    expect(":");expect("{");
                    while(current!="}"){
                        if(eat("KEEP")){expect("(");patterns(out,true);expect(")");}
                        else patterns(out,false);
                        optional_end();
                    }
                    expect("}");optional_end();require(!out.patterns.empty(),"empty output section");
                    result.sections.push_back(std::move(out));require(result.sections.size()<=limits.proposals,"LD section limit");
                }expect("}");
            }else throw std::invalid_argument("unsupported LD directive: "+current);
            optional_end();
        }return result;
    }
};
}
LdScript parse_ld(std::string_view src,Limits l) {
    check_limits(l);require(src.size()<=l.bytes && src.find('\0')==src.npos,"LD script byte limit");return Parser(src,l).run();
}
bool glob(std::string_view p,std::string_view s){
    std::size_t i=0,j=0,star=p.npos,match=0;
    while(j<s.size()){
        if(i<p.size() && (p[i]=='?'||p[i]==s[j])){++i;++j;}
        else if(i<p.size() && p[i]=='*'){star=i++;match=j;}
        else if(star!=p.npos){i=star+1;j=++match;}
        else return false;
    }
    while(i<p.size() && p[i]=='*')++i;
    return i==p.size();
}
}
