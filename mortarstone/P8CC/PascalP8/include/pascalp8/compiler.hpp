#pragma once
#include <p8code/p8code.hpp>
#include <charconv>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>

namespace pascalp8 {
using namespace p8code;
using O = Opcode;
struct Diagnostic : Error {
    std::size_t line, column;
    Diagnostic(std::size_t l,std::size_t c,const std::string& msg)
        : Error(std::to_string(l)+":"+std::to_string(c)+": "+msg),line(l),column(c) {}
};
struct Token {
    enum Category { identifier, number, string, symbol, eof } category;
    std::string text;
    std::size_t line,column;
};
inline std::vector<Token> lex(std::string_view src) {
    require(src.size()<=1024*1024,"Pascal-P8 source exceeds 1 MiB");
    std::vector<Token> out;
    std::size_t p=0,line=1,col=1;
    auto peek=[&](std::size_t k=0){return p+k<src.size()?src[p+k]:'\0';};
    auto next=[&](){char c=src[p++];if(c=='\n'){++line;col=1;}else ++col;return c;};
    auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    auto digit=[](char c){return c>='0'&&c<='9';};
    while(p<src.size()){
        char c=peek();if(c==' '||c=='\t'||c=='\r'||c=='\n'){next();continue;}
        auto l=line,k=col;
        if(c=='/'&&peek(1)=='/'){while(p<src.size()&&peek()!='\n')next();continue;}
        if(c=='{'||(c=='('&&peek(1)=='*')){
            bool brace=c=='{';next();if(!brace)next();
            while(p<src.size()&&!(brace?peek()=='}':peek()=='*'&&peek(1)==')'))next();
            if(p==src.size())throw Diagnostic(l,k,"unterminated comment");
            next();if(!brace)next();continue;
        }
        Token t{Token::symbol,"",l,k};
        if(alpha(c)){t.category=Token::identifier;while(alpha(peek())||digit(peek())){
            char d=next();t.text+=d>='A'&&d<='Z'?char(d+32):d;
        }}
        else if(digit(c)){t.category=Token::number;while(digit(peek()))t.text+=next();}
        else if(c=='\''){
            t.category=Token::string;next();bool ended=false;
            while(p<src.size()){
                char d=next();if(d=='\''){if(peek()=='\''){next();t.text+='\'';}else{ended=true;break;}}
                else t.text+=d;
            }if(!ended)throw Diagnostic(l,k,"unterminated string");
            if(!valid_utf8(t.text))throw Diagnostic(l,k,"invalid UTF-8 string");
        }else{
            if(std::string_view("():;,.[]=<>+-*/^|").find(c)==std::string_view::npos)
                throw Diagnostic(l,k,"unexpected character");
            t.text+=next();
            if((c==':'&&peek()=='=')||(c=='<'&&(peek()=='='||peek()=='>'))||(c=='>'&&peek()=='=')
               ||(c=='.'&&peek()=='.'))t.text+=next();
        }
        if(out.size()>=max_code)throw Diagnostic(l,k,"token budget exceeded");
        out.push_back(std::move(t));
    }
    out.push_back({Token::eof,"",line,col});return out;
}
struct TypeNames { std::vector<std::string> fields, variants; };
struct Variable { Id type, slot; enum Storage { local, capture, global, tls, task } storage=local; };
struct Routine { Id id; enum Mode { sync, async, generator, closure, actor, native } mode=sync; Id callable=none; };
struct Intrinsic { Signature sig; O op; std::vector<std::int64_t> operands; };

class Compiler {
    std::vector<Token> tokens_;
    std::size_t pos_=0,depth_=0,instructions_=0;
    Module m_;
    std::map<std::string,Id> types_{{"boolean",boolean},{"integer",i32},{"longint",i64},{"byte",u8},{"word",u16},{"cardinal",u32},{"int64",i64},{"qword",u64},{"i8",i8},{"u8",u8},{"i16",i16},{"u16",u16},{"i32",i32},{"u32",u32},{"i64",i64},{"u64",u64}};
    std::map<Id,TypeNames> names_;
    std::map<std::string,Variable> vars_, globals_;
    std::map<std::string,Routine> routines_;
    std::set<std::string> forward_;
    std::set<Id> loop_counters_;
    std::map<std::string,Intrinsic> intrinsics_;
    std::map<std::string,Id> witnesses_;
    std::map<std::string,Constant> constants_;
    Id current_=none,block_=none,region_=0;
    unsigned arith_=0;
    bool generator_=false;
    std::optional<Variable> result_var_;
    bool result_used_=false;
    std::map<std::tuple<Id,Id,Id>,Token> locations_; // instruction source location
    struct Nest {Compiler& c;explicit Nest(Compiler& x):c(x){c.must(++c.depth_<=128,"source nesting limit");}~Nest(){--c.depth_;}};
    const Token& tok(std::size_t n=0) const {return tokens_[std::min(pos_+n,tokens_.size()-1)];}
    [[noreturn]] void fail(const std::string& msg) const {throw Diagnostic(tok().line,tok().column,msg);}
    void must(bool b,const std::string& msg) const {if(!b)fail(msg);}
    bool is(std::string_view s) const {return tok().category!=Token::string&&tok().category!=Token::eof&&tok().text==s;}
    bool accept(std::string_view s){if(!is(s))return false;++pos_;return true;}
    void need(std::string_view s){if(!accept(s))fail("expected '"+std::string(s)+"'");}
    std::string ident(){must(tok().category==Token::identifier,"expected identifier");return tokens_[pos_++].text;}
    std::string literal(){must(tok().category==Token::string,"expected Pascal string literal");return tokens_[pos_++].text;}
    Word number(){must(tok().category==Token::number,"expected unsigned decimal integer");
        auto s=tok().text;Word n=0;auto r=std::from_chars(s.data(),s.data()+s.size(),n);
        must(r.ec==std::errc{}&&r.ptr==s.data()+s.size(),"integer literal overflow");++pos_;return n;}
    Id index(){auto n=number();must(n<none,"descriptor index overflow");return static_cast<Id>(n);}
    void feature(Word bits){m_.required|=bits;for(bool again=true;again;){auto old=m_.required;for(auto p:profiles)if(m_.required&p.bit)m_.required|=p.dependencies;again=old!=m_.required;}}
    Id intern(Type t){
        if(auto d=kind_decl(t.kind))feature(d->feature);
        if(t.kind==Kind::own||t.kind==Kind::builder||t.kind==Kind::buffer)feature(2);
        if(closure_kind(t.kind))feature(4);
        if(t.kind==Kind::future)feature(8);
        if(t.kind==Kind::tx||t.kind==Kind::rx)feature(16);
        for(Id i=0;i<m_.types.size();++i)if(m_.types[i]==t)return i;
        must(m_.types.size()<max_items,"type budget exceeded");m_.types.push_back(std::move(t));return static_cast<Id>(m_.types.size()-1);
    }
    Id unary(Kind k,Id t=0){return intern({k,t,{}});}
    Id record(std::vector<Id> v){return intern({Kind::record,0,{std::move(v)}});}
    Id sum(std::vector<std::vector<Id>> v){return intern({Kind::sum,0,std::move(v)});}
    Id unit(){return record({});}
    Id future(Id t){return unary(Kind::future,t);}
    Id text_type(){return unary(Kind::utf8);}
    Type type(Id t) const {return at(m_.types,t);}
    bool copy(Id t) const {return copy_type(at(m_.types,t));}
    Id named_type(const std::string& n) const {auto i=types_.find(n);must(i!=types_.end(),"unknown type '"+n+"'");return i->second;}
    Routine routine(const std::string& n) const {auto i=routines_.find(n);must(i!=routines_.end(),"unknown routine '"+n+"'");return i->second;}
    Id signature(Signature s){for(Id i=0;i<m_.signatures.size();++i)if(m_.signatures[i]==s)return i;
        must(m_.signatures.size()<max_items,"signature budget exceeded");m_.signatures.push_back(std::move(s));return static_cast<Id>(m_.signatures.size()-1);}
    Signature sig(Routine r) const {return at(m_.signatures,r.mode==Routine::native?at(m_.imports,r.id):at(m_.functions,r.id).signature);}
    Function& fn(){return m_.functions[current_];}
    const Function& fn() const {return m_.functions[current_];}
    Id newblock(std::vector<StackType> input={}){
        must(fn().blocks.size()<max_items,"block budget exceeded");fn().blocks.push_back({std::move(input),{}});return static_cast<Id>(fn().blocks.size()-1);}
    void emit(O op,std::vector<std::int64_t> args={}){
        must(block_!=none,"unreachable statement");auto info=lookup(op);
        must(info&&args.size()==operand_count(*info),"invalid instruction operand count");
        must(++instructions_<=max_code,"instruction budget exceeded");feature(info->requires_mask);
        locations_[{current_,block_,static_cast<Id>(fn().blocks[block_].code.size())}]=tok();
        fn().blocks[block_].code.push_back({op,std::move(args)});
        if(info->terminator)block_=none;
    }
    void jump(Id b){emit(O::UJP,{b});}
    Id slot(Id t){const auto& sg=m_.signatures[fn().signature];auto n=sg.params.size()+fn().captures.size()+fn().locals.size();
        must(n<max_stack,"frame budget exceeded");fn().locals.push_back(t);return static_cast<Id>(n);}
    Variable var(const std::string& n) const {
        if(auto i=vars_.find(n);i!=vars_.end())return i->second;
        if(auto i=globals_.find(n);i!=globals_.end())return i->second;
        fail("unknown variable '"+n+"'");
    }
    void declare(const std::string& n,Variable v){must(!vars_.contains(n)&&!constants_.contains(n)&&!types_.contains(n),"duplicate/conflicting variable '"+n+"'");vars_[n]=v;}
    void discard(Id t){emit(copy(t)?O::POP:O::DROP,copy(t)?std::vector<std::int64_t>{}:std::vector<std::int64_t>{t});}
    void place(Variable v){
        switch(v.storage){case Variable::local:emit(O::LDA,{0,v.slot});break;case Variable::capture:emit(O::UPLDA,{v.slot});break;
        case Variable::global:emit(O::GLDA,{v.slot});break;case Variable::tls:emit(O::TLS_LDA,{v.slot});break;case Variable::task:emit(O::TASK_LDA,{v.slot});break;}
    }
    void load(Variable v,bool move=false) {
        must(!move||v.storage!=Variable::local||!loop_counters_.contains(v.slot),"cannot move active for counter");
        if(v.storage==Variable::local){
            if(fn().async)emit(move?O::FRAME_TAK:O::FRAME_LOD,{v.slot});
            else emit(move?O::TAK:O::LOD,{0,v.slot});
        }else if(v.storage==Variable::capture)emit(move?O::UPTAK:O::UPLOD,{v.slot});
        else if(v.storage==Variable::global)emit(move?O::GTAK:O::GLOD,{v.slot});
        else{must(!move,"thread/task-local values are not movable");place(v);emit(O::P_LOD,{v.type});}
    }
    void store_value(Variable v,bool init){
        must(v.storage!=Variable::local||!loop_counters_.contains(v.slot),"cannot modify active for counter");
        if(v.storage==Variable::local){
            if(fn().async)emit(init?O::FRAME_STR:O::FRAME_REPL,{v.slot});
            else emit(init?O::STR:O::REPL,{0,v.slot});
        }else if(v.storage==Variable::capture)emit(init?O::UPSTR:O::UPREPL,{v.slot});
        else if(v.storage==Variable::global)emit(init?O::GSTR:O::GREPL,{v.slot});
        else {must(!init,"thread/task storage is already initialized");place(v);emit(O::SWAP);emit(O::P_REPL,{v.type});}
        if(!init)discard(v.type);
    }
    void constant(Id t,Word bits) {
        Constant c{t,bits};Id id=0;
        for(;id<m_.constants.size();++id)if(m_.constants[id]==c)break;
        if(id==m_.constants.size()){must(id<max_items,"constant budget exceeded");m_.constants.push_back(c);}
        emit(O::LDC,{t,id});
    }
    Id constant_id(Id t,Word bits){Constant c{t,bits};for(Id i=0;i<m_.constants.size();++i)if(m_.constants[i]==c)return i;
        must(m_.constants.size()<max_items,"constant budget exceeded");m_.constants.push_back(c);return static_cast<Id>(m_.constants.size()-1);}
    Id string_value(std::string s){
        auto t=text_type();must(m_.texts.size()<max_items,"text pool limit");auto i=static_cast<Id>(m_.texts.size());m_.texts.push_back(std::move(s));constant(t,i);return t;
    }
    void same(Id actual,Id expected){must(actual==expected,"type mismatch (type "+std::to_string(actual)+", expected "+std::to_string(expected)+")");}
    void same(const std::vector<Id>& a,const std::vector<Id>& b){must(a==b,"argument/result type or arity mismatch");}
    Id one(std::vector<Id> r){must(r.size()==1,"expected one value");return r[0];}
    Id type_spec(){
        Nest guard(*this);
        if(accept("set")){need("of");same(type_spec(),u8);return intern({Kind::set64,u8,{}});}
        if(accept("char"))return intern({Kind::character,8,{}});
        if(accept("unicodechar"))return intern({Kind::character,32,{}});
        if(accept("(")){
            std::vector<std::string> n{ident()};while(accept(","))n.push_back(ident());need(")");
            auto t=intern({Kind::enumeration,static_cast<Id>(n.size()),{}});
            for(Id i=0;i<n.size();++i){must(!constants_.contains(n[i]),"duplicate enumeration member");constants_[n[i]]={t,i};}return t;
        }
        if(accept("array")){need("[");auto n=index();need("]");need("of");auto t=type_spec();must(n&&n<=max_items,"array length outside profile");return intern({Kind::array,n,{std::vector<Id>(n,t)}});}
        if(accept("record")){std::vector<Id> fields;TypeNames names;
            while(!accept("end")){auto n=ident();need(":");auto t=type_spec();need(";");must(std::find(names.fields.begin(),names.fields.end(),n)==names.fields.end(),"duplicate field");names.fields.push_back(n);fields.push_back(t);}
            auto id=record(fields);if(!names.fields.empty()){if(names_.contains(id))must(names_[id].fields==names.fields,"identical record layout has different field names");names_[id]=std::move(names);}return id;
        }
        if(accept("sum")){std::vector<std::vector<Id>> vv;TypeNames names;
            do{auto n=ident();must(std::find(names.variants.begin(),names.variants.end(),n)==names.variants.end(),"duplicate variant");names.variants.push_back(n);std::vector<Id> v;
                if(accept("(")){if(!accept(")")){do{v.push_back(type_spec());}while(accept(","));need(")");}}
                vv.push_back(std::move(v));
            }while(accept("|"));need("end");
            auto id=sum(vv);if(names_.contains(id))must(names_[id].variants==names.variants,"identical sum layout has different variant names");names_[id]=std::move(names);return id;
        }
        auto n=ident();
        if(n=="unit")return unit();
        if(n=="string"||n=="utf8")return text_type();
        if(n=="closure"||n=="generator"){
            need("of");auto r=routine(ident());must(r.callable!=none&&((n=="closure"&&r.mode==Routine::closure)||(n=="generator"&&r.mode==Routine::generator)),"incompatible callable type");return r.callable;
        }
        if(n=="session"){need("<");auto protocol_id=type_spec();need(",");auto state=index();need(",");auto role=index();need(">");
            return intern({Kind::session_endpoint,protocol_id,{{state,role}}});}
        if(n=="option"||n=="outcome"||n=="send_status"||n=="recv_status"){
            need("<");auto t=type_spec();need(">");if(n=="option")return sum({{},{t}});
            if(n=="send_status")return sum({{},{t},{t}});
            return sum({{t},{},{}});
        }
        if(n=="own"||n=="future"||n=="tx"||n=="rx"||n=="builder"||n=="buffer"){
            need("<");auto t=type_spec();need(">");return unary(n=="own"?Kind::own:n=="future"?Kind::future:n=="tx"?Kind::tx:n=="rx"?Kind::rx:n=="builder"?Kind::builder:Kind::buffer,t);
        }
        if(auto d=kind_decl(n);d&&d->kind!=Kind::generator&&d->kind!=Kind::behavior&&d->kind!=Kind::session_endpoint&&d->kind!=Kind::array&&d->kind!=Kind::character&&d->kind!=Kind::enumeration){
            Id t=0;if(d->typed){need("<");t=type_spec();need(">");}return unary(d->kind,t);
        }
        return named_type(n);
    }
    // Recursive declarations reserve a descriptor only when a self-reference is
    // encountered; the final named sum/record replaces that reservation.
    void type_decl(){
        auto n=ident();must(!types_.contains(n)&&!constants_.contains(n)&&!routines_.contains(n)&&!intrinsics_.contains(n)&&!globals_.contains(n),"duplicate/conflicting type name");need("=");
        if(is("recursive")){
            need("recursive");must(m_.types.size()<max_items,"type budget exceeded");
            Id id=static_cast<Id>(m_.types.size());m_.types.push_back({Kind::record,0,{{}}});types_[n]=id;
            // Unique sentinel prevents structural interning with placeholder.
            m_.types[id].arg=none;
            auto actual=type_spec();must(actual==m_.types.size()-1&&actual!=id,"recursive declaration needs fresh aggregate layout");
            auto t=type(actual);must(t.kind==Kind::sum||t.kind==Kind::record,"recursive type must be aggregate");
            m_.types[id]=std::move(t);m_.types.pop_back();if(names_.contains(actual)){names_[id]=std::move(names_[actual]);names_.erase(actual);}
        }else types_[n]=type_spec();
        need(";");
    }
    Id variant(Id t){
        if(tok().category==Token::number){auto v=index();must(v<type(t).variants.size(),"variant index out of range");return v;}
        auto n=ident();auto i=names_.find(t);must(i!=names_.end(),"unnamed sum: use numeric variant");
        auto j=std::find(i->second.variants.begin(),i->second.variants.end(),n);must(j!=i->second.variants.end(),"unknown variant '"+n+"'");return static_cast<Id>(j-i->second.variants.begin());
    }
    std::vector<Id> args(){
        std::vector<Id> out;need("(");if(!accept(")")){do{out.push_back(one(expr()));}while(accept(","));need(")");}return out;
    }
    // A Pascal designator is materialized as a place only when needed.
    Id projection(Variable v){
        place(v);Id t=v.type;
        while(is(".")||is("[")){
            auto desc=type(t);
            if(accept(".")){must(desc.kind==Kind::record||desc.kind==Kind::guard,"field selection needs a record or guard");
                Id field=0;if(tok().category==Token::number)field=index();else{auto n=ident();auto i=names_.find(t);must(i!=names_.end(),"unnamed record: use field index");auto j=std::find(i->second.fields.begin(),i->second.fields.end(),n);must(j!=i->second.fields.end(),"unknown field");field=static_cast<Id>(j-i->second.fields.begin());}
                if(desc.kind==Kind::record){must(field<desc.variants[0].size(),"field out of range");t=desc.variants[0][field];}
                else{must(field==0,"indirection has only field zero");t=desc.arg;}
                emit(O::P_FIELD,{field});
            }else{need("[");must(desc.kind==Kind::array,"indexing needs fixed array");auto ix=one(expr());if(ix!=u64){must(integer(type(ix)),"integer index required");emit(O::CONV,{ix,u64,0});}need("]");t=desc.variants[0][0];emit(O::P_INDEX,{t});}
        }return t;
    }
    std::vector<Id> invoke_routine(Routine r,const std::vector<Id>& a){
        auto s=sig(r);same(a,s.params);
        switch(r.mode){
        case Routine::sync:emit(O::CAL,{r.id,0});return s.results;
        case Routine::native:emit(O::CAL_NATIVE,{r.id});return s.results;
        case Routine::async:emit(O::A_NEW,{r.id});return {future(s.results[0])};
        case Routine::generator:emit(O::GEN_NEW,{r.id});return {r.callable};
        default:fail("closure/actor requires explicit construction");
        }
    }
    Id await_value(Id t){
        must(fn().async&&!generator_,"await requires an async body");auto d=type(t);must(d.kind==Kind::future,"await expects future");
        auto pending=slot(t),ready=newblock({{d.arg,none}});auto state=static_cast<Id>(fn().resumes.size());fn().resumes.push_back({pending,ready});
        emit(O::AWAIT,{pending,ready,state});block_=ready;return d.arg;
    }
    std::vector<Id> channel_op(const std::string& n,const std::vector<Id>& a){
        must(!a.empty(),"channel operation requires endpoint");auto t=type(a[0]);auto elem=t.arg;
        bool sending=n=="send"||n=="try_send"||n=="offer_send"||n=="tell"||n=="try_tell";
        if(sending){
            must(t.kind==Kind::tx||t.kind==Kind::actor_ref,"expected sender");same(a,{a[0],elem});
            auto status=sum({{},{elem},{elem}});
            if(n=="try_send"||n=="try_tell"){emit(n=="try_send"?O::CHAN_TRY_SEND:O::ACTOR_TRY_TELL);return {a[0],status};}
            if(n=="offer_send"){emit(O::OFFER_SEND);return {unary(Kind::send_offer,elem)};}
            emit(n=="tell"?O::ACTOR_TELL:O::CHAN_SEND);return {future(record({a[0],status}))};
        }
        must(a.size()==1&&(t.kind==Kind::rx||t.kind==Kind::mailbox),"expected receiver");
        if(n=="try_receive"){auto status=sum({{elem},{},{}});emit(O::CHAN_TRY_RECV);return {a[0],status};}
        if(n=="offer_receive"){emit(O::OFFER_RECV);return {unary(Kind::recv_offer,elem)};}
        emit(t.kind==Kind::mailbox?O::ACTOR_RECV:O::CHAN_RECV);return {future(record({a[0],sum({{},{elem}})}))};
    }
    void offer_result_types(Id id){
        auto t=type(id);
        if(t.kind==Kind::send_offer)record({unary(Kind::tx,t.arg),sum({{},{t.arg},{t.arg}})});
        else if(t.kind==Kind::recv_offer)record({unary(Kind::rx,t.arg),sum({{},{t.arg}})});
        else must(t.kind==Kind::timer_offer,"invalid select offer");
    }
    Id select_layout(const std::vector<Id>& a){
        must(!a.empty()&&a.size()<=64,"select arity outside profile");
        unit();for(auto o:a)offer_result_types(o);auto layout=record(a);std::vector<std::vector<Id>> v;
        for(std::size_t i=0;i<a.size();++i){std::vector<Id> fields{offer_result(m_,a[i])};for(std::size_t j=0;j<a.size();++j)if(i!=j)fields.push_back(a[j]);v.push_back(std::move(fields));}
        sum(v);return layout;
    }
    std::vector<Id> builtin(std::string n){
        if(n=="witness_call"){
            need("(");auto name=ident();auto w=witnesses_.find(name);must(w!=witnesses_.end(),"unknown witness");need(",");auto method=index();
            auto desc=m_.witnesses[w->second];must(method<desc.methods.size(),"witness method out of range");std::vector<Id> a;
            while(accept(","))a.push_back(one(expr()));
            need(")");auto sig=at(m_.signatures,desc.signature);same(a,sig.params);emit(O::CALV,{desc.signature,w->second,method});return sig.results;
        }
        if(n=="cell_read"||n=="cell_write"){
            need("(");auto t=projection(var(ident()));auto d=type(t);must(d.kind==Kind::cell,"expected cell place");must(copy(d.arg),"cell access profile requires Copy payload");
            emit(O::CELL_BORROW,{n=="cell_read"?0:1,0});auto result=unary(Kind::cell_result,d.arg);auto success=newblock({{result,0}}),failure=newblock({{result,1}});
            auto table=static_cast<Id>(fn().case_tables.size());fn().case_tables.push_back({success,failure});emit(O::ADT_SWITCH,{result,table});
            block_=failure;emit(O::TRAP,{3});block_=success;emit(O::ADT_UNPACK,{result,0});
            if(n=="cell_write"){need(",");same(one(expr()),d.arg);emit(O::RREPL,{d.arg});discard(d.arg);emit(O::BEND);need(")");return {};}
            need(")");emit(O::RLOD,{d.arg});emit(O::SWAP);emit(O::BEND);return {d.arg};
        }
        if(n=="atomic_load"||n=="atomic_store"||n=="atomic_add"||n=="atomic_cas"){
            need("(");auto t=projection(var(ident()));auto d=type(t);must(d.kind==Kind::atomic,"atomic operation needs atomic place");emit(O::BRS,{0});
            if(n!="atomic_load"){need(",");same(one(expr()),d.arg);if(n=="atomic_cas"){need(",");same(one(expr()),d.arg);}}
            Id order=0,failorder=0;if(accept(",")){order=index();if(n=="atomic_cas"){need(",");failorder=index();}}need(")");if(order||failorder)feature(8192);
            if(n=="atomic_load")emit(O::AT_LOAD,{t,order});else if(n=="atomic_store")emit(O::AT_STORE,{t,order});else if(n=="atomic_add")emit(O::AT_RMW,{t,0,order});else emit(O::AT_CAS,{t,order,failorder});
            if(n=="atomic_store"){emit(O::BEND);return {};}if(n=="atomic_cas"){auto tmp=Variable{d.arg,slot(d.arg)};store_value(tmp,true);emit(O::SWAP);emit(O::BEND);load(tmp,true);return {boolean,d.arg};}
            emit(O::SWAP);emit(O::BEND);return {d.arg};
        }
        if(n=="read_managed"){need("(");auto v=var(ident());auto t=projection(v);auto d=type(t);must(d.kind==Kind::rc||d.kind==Kind::arc||d.kind==Kind::gc,"expected managed value");need(")");emit(O::BRS,{0});emit(O::R_FIELD,{0,0});emit(O::RLOD,{d.arg});auto tmp=Variable{d.arg,slot(d.arg)};store_value(tmp,true);emit(O::BJOIN);emit(O::BEND);load(tmp,true);return {d.arg};}
        if(n=="move"||n=="clone"||n=="borrow"||n=="slice_get"||n=="slice_len"||n=="slice_subget"){
            need("(");auto v=var(ident());
            if(n=="move"){if(is(".")||is("[")){auto t=projection(v);emit(O::P_TAK,{t});need(")");return {t};}load(v,true);need(")");return {v.type};}
            if(n=="clone"){must(v.storage==Variable::local||v.storage==Variable::capture,"clone requires local or capture");must(clone_type(type(v.type)),"type lacks Clone");if(copy(v.type))load(v);else{load(v,true);emit(O::CLONE,{v.type});store_value(v,true);}need(")");return {v.type};}
            auto t=projection(v);
            if(n=="borrow"){need(")");emit(O::BRS,{0});emit(O::RLOD,{t});emit(O::SWAP);emit(O::BEND);return {t};}
            auto d=type(t);must(d.kind==Kind::array||d.kind==Kind::buffer,"slice requires array or buffer");
            auto elem=d.kind==Kind::array?d.variants[0][0]:d.arg;
            if(d.kind==Kind::array){emit(O::BRS,{0});emit(O::SLICE_MAKE,{elem});}else emit(O::BUF_BORROW,{0,0});
            if(n=="slice_subget"){for(int i=0;i<2;++i){need(",");auto ix=one(expr());if(ix!=u64)emit(O::CONV,{ix,u64,0});}emit(O::SLICE_SUB,{elem});}
            if(n=="slice_get"||n=="slice_subget"){need(",");auto ix=one(expr());if(ix!=u64)emit(O::CONV,{ix,u64,0});emit(O::SLICE_GET,{elem});}
            else emit(O::SLICE_LEN);
            need(")");emit(O::SWAP);emit(O::SLICE_END);return {n=="slice_len"?u64:elem};
        }
        if(n=="closure"||n=="stackclosure"){
            need("(");auto r=routine(ident());must(r.mode==Routine::closure,"expected capturing routine");std::vector<Id> a;
            while(accept(","))a.push_back(one(expr()));
            need(")");same(a,m_.functions[r.id].captures);
            auto mode=type(r.callable).kind==Kind::closure_shared?0:type(r.callable).kind==Kind::closure_mut?1:2;
            if(n=="closure")emit(O::CLNEW_HEAP,{r.id,r.id,mode});
            else emit(O::CLNEW_STACK,{r.id,r.id,mode,region_});
            return {r.callable};
        }
        if(n=="call"||n=="invoke"){
            need("(");Id t;
            if(n=="invoke"){auto v=var(ident());t=projection(v);auto k=type(t).kind;must(k==Kind::closure_shared||k==Kind::closure_mut,"invoke requires Fn/FnMut place");emit(k==Kind::closure_mut?O::BRM:O::BRS,{0});}
            else t=one(expr());
            auto d=type(t);must(closure_kind(d.kind),"expected closure");std::vector<Id> a;
            while(accept(","))a.push_back(one(expr()));
            need(")");auto sid=at(m_.functions,d.arg).signature;auto s=at(m_.signatures,sid);same(a,s.params);
            if(n=="call")emit(O::CALC_O,{sid});else{emit(d.kind==Kind::closure_mut?O::CALC_M:O::CALC_S,{sid});must(s.results.size()<=1,"borrowed call supports at most one result");if(!s.results.empty())emit(O::SWAP);emit(O::BEND);}
            return s.results;
        }
        if(n=="channel"||n=="mobile_channel"||n=="buffer_new"){
            need("<");auto t=type_spec();need(">");auto a=args();
            if(n=="channel"||n=="mobile_channel"){same(a,{u32});if(n=="mobile_channel"||type(t).kind==Kind::tx||type(t).kind==Kind::rx||type(t).kind==Kind::actor_ref)feature(32);emit(O::CHAN_NEW,{t});return {unary(Kind::tx,t),unary(Kind::rx,t)};}
            same(a,{u64});emit(O::BUF_NEW,{t});return {unary(Kind::builder,t)};
        }
        if(n=="spawn_actor"){
            need("(");auto r=routine(ident());must(r.mode==Routine::actor,"expected actor routine");need(",");auto s=sig(r);same(one(expr()),s.params[0]);need(",");
            constant(r.callable,0);same(one(expr()),u32);need(")");auto message=type(s.params[1]).arg;emit(O::ACTOR_SPAWN,{r.id,message});return {unary(Kind::actor_ref,message)};
        }
        if(n=="open_session"){
            need("<");auto p=type_spec();need(">");need("(");need(")");feature(2048);auto actions=protocol(m_,p);
            for(Id i=0;i<=actions.size();++i)for(Id role=0;role<2;++role)intern({Kind::session_endpoint,p,{{i,role}}});
            emit(O::SESSION_NEW,{p});return {session_type(m_,p,0,0),session_type(m_,p,0,1)};
        }
        if(n=="command_template"){
            need("(");CommandDesc d{literal(),0,{}};need(",");d.arity=index();must(d.arity<=1024,"template arity limit");
            while(accept(",")){if(tok().category==Token::string)d.args.push_back({none,literal()});
                else{auto i=index();must(i<d.arity,"template slot out of range");d.args.push_back({i,{}});}}
            need(")");auto layout=record(std::vector<Id>(d.arity,text_type()));auto ct=unary(Kind::command_template,layout);
            must(m_.commands.size()<max_items,"command pool limit");auto id=static_cast<Id>(m_.commands.size());m_.commands.push_back(std::move(d));constant(ct,id);return {ct};
        }
        if(n=="shell"){
            need("(");auto program=literal();CommandDesc d{program,0,{}};while(accept(","))d.args.push_back({none,literal()});need(")");
            auto layout=unit(),ct=unary(Kind::command_template,layout);must(m_.commands.size()<max_items,"command pool limit");auto id=static_cast<Id>(m_.commands.size());m_.commands.push_back(std::move(d));constant(ct,id);emit(O::CMD_BIND,{layout});return {sum({{unary(Kind::command)},{i32}})};
        }
        if(n=="stack_value"){
            need("(");auto t=type_spec();need(",");must(copy(t),"stack_value requires Copy type");must(region_==0,"nested temporary region not supported");
            auto r=static_cast<Id>(instructions_+1);emit(O::REG_ENTER,{r});region_=r;emit(O::ALLOCA,{t,r});emit(O::BINIT,{r});same(one(expr()),t);need(")");emit(O::RINIT,{t});emit(O::RLOD,{t});emit(O::SWAP);emit(O::BEND);emit(O::REG_LEAVE,{r});region_=0;return {t};
        }
        auto a=args();
        if(n=="send"||n=="try_send"||n=="receive"||n=="try_receive"||n=="offer_send"||n=="offer_receive"||n=="tell"||n=="try_tell")return channel_op(n,a);
        if(n=="box"||n=="rc_new"||n=="arc_new"||n=="gc_new"||n=="cell_new"||n=="mutex_new"){
            auto t=one(a);auto op=n=="box"?O::BOX:n=="rc_new"?O::RC_NEW:n=="arc_new"?O::ARC_NEW:n=="gc_new"?O::GC_NEW:n=="cell_new"?O::CELL_NEW:O::MUTEX_NEW;
            auto k=n=="box"?Kind::own:n=="rc_new"?Kind::rc:n=="arc_new"?Kind::arc:n=="gc_new"?Kind::gc:n=="cell_new"?Kind::cell:Kind::mutex;emit(op,{t});return {unary(k,t)};
        }
        if(n=="unbox"||n=="pin"||n=="unpin"){
            auto t=one(a);auto d=type(t);
            if(n=="unpin"){must(d.kind==Kind::pinned,"expected pinned owner");emit(O::PIN_INTO,{type(d.arg).arg});return {d.arg};}
            must(d.kind==Kind::own,"expected owned value");emit(n=="pin"?O::PIN_NEW:O::UNBOX,{d.arg});return {n=="pin"?unary(Kind::pinned,t):d.arg};
        }
        if(n=="buffer_put"||n=="buffer_seal"){must(!a.empty()&&type(a[0]).kind==Kind::builder,"expected buffer builder");auto t=type(a[0]).arg;
            if(n=="buffer_put"){same(a,{a[0],t});emit(O::BUF_PUT,{t});return {a[0]};}
            must(a.size()==1,"buffer_seal arity");emit(O::BUF_SEAL,{t});return {unary(Kind::buffer,t)};
        }
        if(n=="timer"||n=="offer_timer"){same(a,{u64});emit(n=="timer"?O::TIMER_NEW:O::OFFER_TIMER,n=="timer"?std::vector<std::int64_t>{0}:std::vector<std::int64_t>{});return {n=="timer"?future(unit()):unary(Kind::timer_offer)};}
        if(n=="nursery"){must(a.empty(),"nursery takes no arguments");emit(O::NURS_ENTER,{0});return {unary(Kind::nursery)};}
        if(n=="spawn"){must(a.size()==2&&type(a[0]).kind==Kind::nursery&&type(a[1]).kind==Kind::future,"spawn requires nursery and future");emit(O::TASK_SPAWN,{0});return {a[0],unary(Kind::join,type(a[1]).arg)};}
        if(n=="join"||n=="cancel"){auto t=one(a);must(type(t).kind==Kind::join,"expected join handle");emit(n=="join"?O::TASK_JOIN:O::TASK_CANCEL);return {n=="join"?future(sum({{type(t).arg},{},{}})):t};}
        if(n=="close_nursery"){same(a,{unary(Kind::nursery)});emit(O::NURS_EXIT);return {future(unit())};}
        if(n=="close_sender"||n=="close_receiver"){auto t=one(a);must(type(t).kind==(n=="close_sender"?Kind::tx:Kind::rx),"wrong endpoint direction");emit(n=="close_sender"?O::CHAN_CLOSE_TX:O::CHAN_CLOSE_RX);return {};}
        if(n=="clone_sender"){auto t=one(a);must(type(t).kind==Kind::tx,"expected sender");emit(O::CHAN_CLONE_TX);return {t,t};}
        if(n=="select"){auto layout=select_layout(a);unary(Kind::select_set,layout);emit(O::SELECT_NEW,{layout});emit(O::SELECT_AWAIT);return {future(choice_type(m_,layout))};}
        if(n=="cancel_offer"){auto t=type(one(a));emit(O::OFFER_CANCEL);if(t.kind==Kind::send_offer)return {unary(Kind::tx,t.arg),t.arg};if(t.kind==Kind::recv_offer)return {unary(Kind::rx,t.arg)};must(t.kind==Kind::timer_offer,"expected offer");return {u64};}
        if(n=="session_send"||n=="session_receive"){
            must(!a.empty(),"expected session endpoint");auto t=type(a[0]);must(t.kind==Kind::session_endpoint,"expected session endpoint");auto state=t.variants[0][0],role=t.variants[0][1];auto actions=protocol(m_,t.arg);must(state<actions.size(),"completed session");
            auto action=type(actions[state]);bool send=n=="session_send";must(send==((action.kind==Kind::tx)!=(role!=0)),"incorrect session action");if(send)same(a,{a[0],action.arg});else must(a.size()==1,"receive arity");
            auto next=intern({Kind::session_endpoint,t.arg,{{state+1,role}}});auto result=send?sum({{next},{}}):sum({{next,action.arg},{}});emit(O::SESSION_ADVANCE,{send?0:1});return {future(result)};
        }
        if(n=="next"){auto g=one(a);auto t=type(g);must(t.kind==Kind::generator,"expected generator");auto r=m_.signatures[m_.functions[t.arg].signature].results[0];emit(O::GEN_NEXT);return {sum({{t.variants[0][0],g},{r}})};}
        if(n=="regex"){same(a,{text_type()});emit(O::LDI,{u32,0});emit(O::RX_COMPILE,{0});return {sum({{unary(Kind::regex)},{i32}})};}
        if(n=="regex_match"||n=="regex_find"){auto rx=unary(Kind::regex),str=text_type();same(a,{rx,str});emit(n=="regex_match"?O::RX_ISMATCH:O::RX_FIND);return {rx,str,n=="regex_match"?boolean:sum({{},{record({u64,u64})}})};}
        if(n=="lock"){auto t=type(one(a));must(t.kind==Kind::mutex,"expected mutex");emit(O::LOCK);return {future(unary(Kind::guard,t.arg))};}
        if(n=="unlock"){auto t=type(one(a));must(t.kind==Kind::guard,"expected guard");emit(O::UNLOCK);return {unary(Kind::mutex,t.arg)};}
        if(n=="bind_command"){
            must(!a.empty()&&type(a[0]).kind==Kind::command_template,"expected command template");auto layout=type(a[0]).arg;
            same(std::vector<Id>(a.begin()+1,a.end()),type(layout).variants[0]);emit(O::CMD_BIND,{layout});return {sum({{unary(Kind::command)},{i32}})};
        }
        if(n=="ord"){auto t=one(a);emit(O::ORD,{t});return {i64};}
        if(n=="chr"||n=="unicodechr"){same(a,{u32});auto t=intern({Kind::character,n=="chr"?8u:32u,{}});emit(O::CHR,{t});return {t};}
        if(n=="set_empty"||n=="set_add"||n=="set_remove"||n=="set_contains"||n=="set_union"||n=="set_intersection"||n=="set_difference"||n=="set_subset"||n=="set_range"){
            auto t=intern({Kind::set64,u8,{}});O code=O::S_NEW;
            if(n=="set_empty")same(a,{});
            else if(n=="set_range"){same(a,{u8,u8});code=O::S_RANGE;}
            else if(n=="set_add"||n=="set_remove"||n=="set_contains"){same(a,{t,u8});code=n=="set_add"?O::S_ADD:n=="set_remove"?O::S_REMOVE:O::S_MEM;}
            else{same(a,{t,t});code=n=="set_union"?O::S_UNION:n=="set_intersection"?O::S_INTERSECT:n=="set_difference"?O::S_DIFF:O::S_SUBSET;}
            emit(code,{t});return {code==O::S_MEM||code==O::S_SUBSET?boolean:t};
        }
        if(n=="actor_self"){must(a.empty(),"actor_self takes no arguments");emit(O::ACTOR_SELF);return {unary(Kind::actor_ref,actor_message(m_,current_))};}
        if(n=="event_wait"){same(a,{unary(Kind::event_cap),u64});emit(O::EVENT_WAIT,{0});return {a[0],future(u64)};}
        if(n=="process_spawn"){same(a,{unary(Kind::process_cap),unary(Kind::command)});emit(O::PROC_SPAWN,{0});return {a[0],sum({{unary(Kind::process)},{i32}})};}
        if(n=="process_wait"){same(a,{unary(Kind::process)});emit(O::PROC_WAIT);return {future(record({a[0],i32}))};}
        fail("unknown function '"+n+"'");
    }
    std::vector<Id> primary(){
        Nest guard(*this);
        if(accept("(")){auto r=expr();need(")");return r;}
        if(accept("await"))return {await_value(one(primary()))};
        if(accept("not")){auto t=one(primary());if(t==boolean){emit(O::LDI,{boolean,0});emit(O::CMP,{boolean,0});}else{must(integer(type(t)),"not requires boolean or integer");emit(O::BNOT,{t});}return {t};}
        if(accept("-")){
            if(tok().category==Token::number){auto n=number();must(n<=2147483648ULL,"negative integer literal overflow");emit(O::LDI,{i32,-static_cast<std::int64_t>(n)});return {i32};}
            auto t=one(primary());must(integer(type(t)),"minus expects integer");emit(O::NEG,{t,arith_});return {t};
        }
        if(tok().category==Token::number){auto n=number();must(n<=2147483647ULL,"integer literal out of range; use a typed literal");emit(O::LDI,{i32,static_cast<std::int64_t>(n)});return {i32};}
        if(tok().category==Token::string)return {string_value(literal())};
        if(accept("true")){emit(O::LDI,{boolean,1});return {boolean};}
        if(accept("false")){emit(O::LDI,{boolean,0});return {boolean};}
        auto n=ident();
        if(auto i=constants_.find(n);i!=constants_.end()){constant(i->second.type,i->second.bits);return {i->second.type};}
        if(auto i=types_.find(n);i!=types_.end()&&(is("(")||is("."))){
            Id t=i->second;auto d=type(t);
            if(accept(".")){must(d.kind==Kind::sum,"variant constructor requires sum");auto v=variant(t);auto a=args();same(a,d.variants[v]);emit(O::ADT_NEW,{t,v});return {t};}
            // A typed decimal literal preserves the entire u64/i64 range.
            if(integer(d)&&is("(")&&(tok(1).category==Token::number||(tok(1).text=="-"&&tok(2).category==Token::number))&&
               ((tok(1).category==Token::number&&tok(2).text==")")||(tok(1).text=="-"&&tok(3).text==")"))){
                need("(");bool neg=accept("-");auto w=number();need(")");
                if(neg){must(d.kind==Kind::sint&&w<=(Word{1}<<(d.arg-1)),"typed negative literal out of range");w=(Word{0}-w)&mask(d.arg);}
                else must(w<=(d.kind==Kind::sint?mask(d.arg-1):mask(d.arg)),"typed literal out of range");
                constant(t,w);return {t};
            }
            auto a=args();if(integer(d)){auto from=one(a);must(integer(type(from)),"integer conversion required");emit(O::CONV,{from,t,arith_});}
            else{must(d.kind==Kind::record||d.kind==Kind::array,"not a constructor");same(a,d.variants[0]);emit(O::REC_NEW,{t});}return {t};
        }
        if(n=="unit"&&is("(")){same(args(),{});auto t=unit();emit(O::REC_NEW,{t});return {t};}
        if(auto i=routines_.find(n);i!=routines_.end()){if(is("("))return invoke_routine(i->second,args());if(!vars_.contains(n)&&!globals_.contains(n)&&sig(i->second).params.empty())return invoke_routine(i->second,{});}
        if(auto i=intrinsics_.find(n);i!=intrinsics_.end()&&is("(")){same(args(),i->second.sig.params);emit(i->second.op,i->second.operands);return i->second.sig.results;}
        if(is("(")||((n=="channel"||n=="mobile_channel"||n=="buffer_new"||n=="open_session")&&is("<")))return builtin(n);
        auto v=var(n);
        if(is(".")||is("[")){auto t=projection(v);emit(O::P_LOD,{t});return {t};}
        must(copy(v.type),"linear value requires move("+n+") or clone("+n+")");load(v);return {v.type};
    }
    int precedence() const {
        if(is("=")||is("<>")||is("<")||is("<=")||is(">")||is(">="))return 1;
        if(is("+")||is("-")||is("or")||is("xor"))return 2;
        if(is("*")||is("div")||is("mod")||is("and")||is("shl")||is("shr"))return 3;
        return 0;
    }
    std::vector<Id> expr(int min=1){
        Nest guard(*this);auto left=primary();
        while(precedence()>=min){int p=precedence();auto op=tok().text;++pos_;auto t=one(left);bool bool_logic=t==boolean&&(op=="and"||op=="or");if(bool_logic)emit(O::ORD,{boolean});auto r=one(expr(p+1));
            if(op=="shl"||op=="shr"){must(integer(type(t)),"shift needs integer");same(r,u32);emit(op=="shl"?O::SHL:O::SHR,op=="shl"?std::vector<std::int64_t>{t}:std::vector<std::int64_t>{t,type(t).kind==Kind::sint?1:0});}
            else{same(t,r);if(p==1){static const std::map<std::string,Id> pred{{"=",0},{"<>",1},{"<",2},{"<=",3},{">",4},{">=",5}};emit(O::CMP,{t,pred.at(op)});t=boolean;}
            else if(t==boolean&&(op=="and"||op=="or"||op=="xor")){
                // Boolean operators are eager; ORD produces canonical 0/1 integers.
                if(op=="xor")emit(O::CMP,{boolean,1});else{emit(O::ORD,{boolean});emit(op=="and"?O::BAND:O::BOR,{i64});emit(O::LDI,{i64,0});emit(O::CMP,{i64,1});}
            }else{must(integer(type(t)),"integer operand required");
                auto code=op=="+"?O::ADD:op=="-"?O::SUB:op=="*"?O::MUL:op=="div"?O::DIV:op=="mod"?O::REM:op=="and"?O::BAND:op=="or"?O::BOR:O::BXOR;
                if(code==O::ADD||code==O::SUB||code==O::MUL||code==O::DIV)emit(code,{t,arith_});else emit(code,{t});}}
            left={t};
        }return left;
    }
    void bind(const std::vector<std::pair<Variable,bool>>& dest,const std::vector<Id>& actual){
        must(dest.size()==actual.size(),"binding arity mismatch");
        std::set<std::pair<int,Id>> seen;for(auto d:dest)must(seen.emplace(d.first.storage,d.first.slot).second,"duplicate binding destination");
        for(std::size_t i=dest.size();i>0;--i){same(actual[i-1],dest[i-1].first.type);store_value(dest[i-1].first,dest[i-1].second);}
    }
    void merge(std::vector<Id> tails){
        tails.erase(std::remove(tails.begin(),tails.end(),none),tails.end());
        if(tails.empty()){block_=none;return;}auto j=newblock();for(auto b:tails){block_=b;jump(j);}block_=j;
    }
    void sequence(std::string_view until){
        while(!is(until)){must(tok().category!=Token::eof,"unexpected end of source");if(accept(";"))continue;
            statement();if(!is(until))need(";");
        }
    }
    void return_stmt(){
        auto r=m_.signatures[fn().signature].results;
        if(!r.empty()){auto a=expr();same(a,r);}
        emit(generator_?O::GEN_RET:fn().async?O::A_RET:O::RET);
    }
    void statement(){
        Nest guard(*this);must(block_!=none,"unreachable statement");
        if(accept("begin")){sequence("end");need("end");return;}
        if(accept("return")||accept("exit")){return_stmt();return;}
        if(accept("tailcall")){auto r=routine(ident());must(r.mode==Routine::sync&&!fn().async,"tailcall needs synchronous noncapturing target and caller");auto sig_target=sig(r);same(args(),sig_target.params);same(sig_target.results,m_.signatures[fn().signature].results);emit(O::TAL,{r.id,0});return;}
        if(accept("if")){
            same(one(expr()),boolean);need("then");auto yes=newblock(),no=newblock();emit(O::FJP,{no,yes});
            block_=yes;statement();auto t=block_;block_=no;
            if(accept("else"))statement();
            merge({t,block_});return;
        }
        if(accept("while")){
            auto test=newblock(),body=newblock(),done=newblock();jump(test);block_=test;
            same(one(expr()),boolean);need("do");emit(O::FJP,{done,body});block_=body;statement();if(block_!=none)jump(test);block_=done;return;
        }
        if(accept("repeat")){
            auto body=newblock();jump(body);block_=body;sequence("until");need("until");same(one(expr()),boolean);
            auto done=newblock();emit(O::FJP,{body,done});block_=done;return;
        }
        if(accept("for")){
            auto v=var(ident());must(integer(type(v.type))&&v.storage==Variable::local,"for variable must be local integer");
            need(":=");same(one(expr()),v.type);store_value(v,false);
            bool down=accept("downto");if(!down)need("to");same(one(expr()),v.type);
            auto limit=Variable{v.type,slot(v.type)};store_value(limit,true);need("do");
            auto test=newblock(),body=newblock(),done=newblock();jump(test);block_=test;
            load(v);load(limit);emit(O::CMP,{v.type,down?5:3});emit(O::FJP,{done,body});block_=body;loop_counters_.insert(v.slot);statement();loop_counters_.erase(v.slot);
            if(block_!=none){load(v);load(limit);emit(O::CMP,{v.type,0});auto step=newblock();emit(O::FJP,{step,done});
                block_=step;load(v);emit(down?O::DEC:O::INC,{v.type,0});store_value(v,false);jump(test);}
            block_=done;load(limit,true);discard(limit.type);return;
        }
        if(accept("case")){
            auto t=one(expr());auto d=type(t);must(d.kind==Kind::sum,"case requires algebraic sum");need("of");
            auto table=static_cast<Id>(fn().case_tables.size());std::vector<Id> targets;
            for(Id i=0;i<d.variants.size();++i)targets.push_back(newblock({{t,i}}));
            fn().case_tables.push_back(targets);emit(O::ADT_SWITCH,{t,table});std::vector<bool> seen(targets.size());std::vector<Id> tails;
            while(!accept("end")){
                auto v=variant(t);must(!seen[v],"duplicate case arm");seen[v]=true;block_=targets[v];emit(O::ADT_UNPACK,{t,v});
                std::vector<std::pair<Variable,bool>> dest;
                if(accept("(")){if(!accept(")")){do{auto x=var(ident());dest.push_back({x,!copy(x.type)});}while(accept(","));need(")");}}
                bind(dest,d.variants[v]);need(":");statement();tails.push_back(block_);if(!is("end"))need(";");
            }
            must(std::all_of(seen.begin(),seen.end(),[](bool x){return x;}),"non-exhaustive case");merge(std::move(tails));return;
        }
        if(accept("yield")){
            must(fn().async,"yield outside coroutine");
            if(generator_){auto gt=generator_type(m_,current_);same(one(expr()),type(gt).variants[0][0]);}
            auto b=newblock(),resume=static_cast<Id>(fn().resumes.size());fn().resumes.push_back({none,b});
            emit(generator_?O::GEN_YIELD:O::TASK_YIELD,{resume});block_=b;return;
        }
        if(accept("raise")){auto t=one(expr());emit(O::RAISE,{t});return;}
        if(accept("try")){
            auto v=var(ident());must(copy(v.type),"exception binding must be Copy");need("do");
            auto handler=newblock({{v.type,none}});auto id=static_cast<Id>(m_.handlers.size());m_.handlers.push_back({current_,v.type,handler});
            emit(O::TRY,{id});statement();auto body=block_;if(body!=none)emit(O::ENDTRY);need("except");
            block_=handler;store_value(v,false);statement();merge({body,block_});return;
        }
        if(accept("defer")){auto t=one(expr());must(type(t).kind==Kind::closure,"defer requires FnOnce");emit(O::DEFER,{region_});return;}
        if(accept("trap")){need("(");auto n=index();need(")");emit(O::TRAP,{n});return;}
        if(accept("safepoint")){emit(O::SAFEPOINT);return;}
        if(accept("become")){auto r=routine(ident());must(r.mode==Routine::actor,"become requires actor behavior");need("(");same(one(expr()),sig(r).params[0]);need(")");constant(r.callable,0);emit(O::ACTOR_BECOME,{r.id});return;}
        if(accept("slice_set")){
            auto v=var(ident());auto d=type(v.type);must(d.kind==Kind::array||d.kind==Kind::buffer,"slice_set requires array or buffer");
            auto t=d.kind==Kind::array?d.variants[0][0]:d.arg;place(v);
            if(d.kind==Kind::array){emit(O::BRM,{0});emit(O::SLICE_MAKE,{t});}else emit(O::BUF_BORROW,{1,0});
            need("[");auto ix=one(expr());if(ix!=u64)emit(O::CONV,{ix,u64,0});need("]");emit(O::R_INDEX,{t,0});
            need(":=");same(one(expr()),t);emit(O::RREPL,{t});discard(t);emit(O::BJOIN);emit(O::SLICE_END);return;
        }
        if(accept("wrapping")||accept("saturating")||accept("checked")){
            auto n=tokens_[pos_-1].text;auto old=arith_;arith_=n=="wrapping"?1:n=="saturating"?2:0;statement();arith_=old;return;
        }
        if(accept("borrow_mut")){
            auto v=var(ident());must(v.storage!=Variable::local||!loop_counters_.contains(v.slot),"cannot mutate active for counter");auto t=projection(v);need(":=");emit(O::BRM,{0});same(one(expr()),t);emit(O::RREPL,{t});discard(t);emit(O::BEND);return;
        }
        if(accept("drop")){auto a=expr();for(auto i=a.rbegin();i!=a.rend();++i)discard(*i);return;}
        if(accept("unpack")){
            auto t=one(expr());auto d=type(t);must(d.kind==Kind::record||d.kind==Kind::array,"unpack requires record or array");
            emit(O::REC_UNPACK,{t});need("into");need("(");std::vector<std::pair<Variable,bool>> dest;
            if(!accept(")")){do{auto v=var(ident());dest.push_back({v,!copy(v.type)});}while(accept(","));need(")");}
            bind(dest,d.variants[0]);return;
        }
        if(accept("bind")){
            need("(");std::vector<std::pair<Variable,bool>> dest;
            if(!accept(")")){do{bool init=accept("init"),replace=accept("replace");auto v=var(ident());dest.push_back({v,init||(!replace&&!copy(v.type))});}while(accept(","));need(")");}
            need(":=");bind(dest,expr());return;
        }
        bool init=accept("init"),replace=accept("replace");
        if(tok().category==Token::identifier&&(vars_.contains(tok().text)||globals_.contains(tok().text))){
            auto v=var(ident());if(result_var_&&v.storage==Variable::local&&v.slot==result_var_->slot)result_used_=true;if(is(".")||is("[")){auto t=projection(v);need(":=");same(one(expr()),t);emit(init?O::P_STR:O::P_REPL,{t});if(!init)discard(t);return;}
            need(":=");same(one(expr()),v.type);store_value(v,init||(!replace&&!copy(v.type)));return;
        }
        must(!init&&!replace,"expected variable assignment");auto a=expr();for(auto i=a.rbegin();i!=a.rend();++i)discard(*i);
    }
    using Binding=std::pair<std::string,Id>;
    std::vector<Binding> parameters(){
        std::vector<Binding> a;need("(");if(!accept(")")){do{
            std::vector<std::string> n{ident()};while(accept(","))n.push_back(ident());need(":");auto t=type_spec();
            for(auto& x:n)a.emplace_back(std::move(x),t);
        }while(accept(";"));need(")");}return a;
    }
    static std::vector<Id> param_types(const std::vector<Binding>& a){std::vector<Id> out;for(auto& x:a)out.push_back(x.second);return out;}
    bool default_init(Variable v){
        auto t=type(v.type);
        if(t.kind==Kind::set64)emit(O::S_NEW,{v.type});
        else if(scalar(t)||t.kind==Kind::enumeration||t.kind==Kind::character)constant(v.type,0);
        else return false;
        store_value(v,true);return true;
    }
    void local_declarations(){
        while(accept("var")||(tok().category==Token::identifier&&(tok(1).text==":"||tok(1).text==","))){
            std::vector<std::string> names{ident()};while(accept(","))names.push_back(ident());need(":");auto t=type_spec();
            bool initialized=false;for(auto& n:names){auto v=Variable{t,slot(t)};declare(n,v);initialized=default_init(v);}
            if(accept(":=")){must(names.size()==1,"initializer requires one variable");same(one(expr()),t);store_value(var(names[0]),!initialized);}
            need(";");
        }
    }
    void body(std::vector<Binding> params,std::vector<Binding> captures,std::string name={}){
        vars_.clear();for(Id i=0;i<params.size();++i)declare(params[i].first,{params[i].second,i});
        for(Id i=0;i<captures.size();++i)declare(captures[i].first,{captures[i].second,i,Variable::capture});
        block_=newblock();result_var_.reset();result_used_=false;
        auto results=m_.signatures[fn().signature].results;
        if(!name.empty()&&!results.empty()){
            Variable v{results[0],slot(results[0])};result_var_=v;declare("result",v);if(name!="result")declare(name,v);
            default_init(v);
        }
        local_declarations();need("begin");sequence("end");need("end");
        if(block_!=none){
            auto r=m_.signatures[fn().signature].results;
            if(r.empty())emit(O::RET);
            else if(result_var_&&result_used_){load(*result_var_,!copy(result_var_->type));emit(generator_?O::GEN_RET:fn().async?O::A_RET:O::RET);}
            else if(fn().async&&!generator_&&r==std::vector<Id>{unit()}){emit(O::REC_NEW,{r[0]});emit(O::A_RET);}
            else fail("routine may finish without return");
        }
    }
    void routine_decl(Routine::Mode mode){
        bool proc=accept("procedure");if(!proc)need("function");auto n=ident();must((!routines_.contains(n)||forward_.contains(n))&&!intrinsics_.contains(n)&&!types_.contains(n)&&!constants_.contains(n)&&!globals_.contains(n),"duplicate/conflicting routine");
        auto params=parameters();std::vector<Id> results;
        if(!proc){need(":");results.push_back(type_spec());}
        else if(mode==Routine::async||mode==Routine::actor)results.push_back(unit());
        Id yielded=none;if(mode==Routine::generator){must(!proc,"generator must have result");need("yields");yielded=type_spec();}
        std::vector<Binding> captures;Kind ck=Kind::closure;
        if(accept("captures")){must(mode==Routine::sync,"captures require synchronous function");mode=Routine::closure;
            if(accept("shared"))ck=Kind::closure_shared;else if(accept("mut"))ck=Kind::closure_mut;
            captures=parameters();
        }
        need(";");auto sid=signature({param_types(params),results});
        if(mode==Routine::native){must(!forward_.contains(n),"native import cannot define a forward routine");for(auto p:param_types(params))must(scalar(type(p)),"native parameter must be scalar");for(auto t:results)must(native_result_type(type(t)),"native result must be scalar or explicit capability");feature(1024);auto id=static_cast<Id>(m_.imports.size());m_.imports.push_back(sid);routines_[n]={id,mode,none};return;}
        auto prev=routines_.find(n);
        if(prev!=routines_.end()){
            must(forward_.contains(n)&&mode==Routine::sync&&prev->second.mode==mode&&m_.functions[prev->second.id].signature==sid,"forward signature mismatch");
            current_=prev->second.id;forward_.erase(n);must(!is("forward"),"duplicate forward declaration");
        }else{
            must(m_.functions.size()<max_items,"routine budget exceeded");current_=static_cast<Id>(m_.functions.size());Function f;f.signature=sid;f.captures=param_types(captures);
            f.async=mode==Routine::async||mode==Routine::actor||mode==Routine::generator;if(f.async)feature(8);m_.functions.push_back(std::move(f));
            Id callable=none;
            if(mode==Routine::closure)callable=unary(ck,current_);
            else if(mode==Routine::generator)callable=intern({Kind::generator,current_,{{yielded}}});
            else if(mode==Routine::actor){must(params.size()==2&&type(params[1].second).kind==Kind::mailbox&&results==std::vector<Id>{unit()},"actor signature must be state, mailbox<T> -> unit");callable=unary(Kind::behavior,current_);}
            routines_[n]={current_,mode,callable};
            if(accept("forward")){must(mode==Routine::sync,"only synchronous noncapturing forward declarations supported");need(";");forward_.insert(n);return;}
        }
        generator_=mode==Routine::generator;body(params,captures,proc?std::string{}:n);need(";");generator_=false;
    }
    void witness_decl(){
        auto name=ident();must(!witnesses_.contains(name),"duplicate witness");need("=");need("(");
        std::vector<Id> methods;Id signature_id=none;
        do{auto r=routine(ident());must(r.mode==Routine::sync,"witness method must be synchronous and noncapturing");auto s=m_.functions[r.id].signature;
            must(signature_id==none||signature_id==s,"witness method signature mismatch");signature_id=s;methods.push_back(r.id);
        }while(accept(","));
        need(")");need(";");must(!m_.signatures[signature_id].params.empty(),"witness needs receiver");feature(16384);
        witnesses_[name]=static_cast<Id>(m_.witnesses.size());m_.witnesses.push_back({signature_id,std::move(methods)});
    }
    void intrinsic_decl(){
        auto n=ident();must(!intrinsics_.contains(n)&&!routines_.contains(n),"duplicate intrinsic");auto params=parameters();Signature s{param_types(params),{}};
        if(accept(":")){if(accept("(")){if(!accept(")")){do{s.results.push_back(type_spec());}while(accept(","));need(")");}}else s.results.push_back(type_spec());}
        need("=");auto op=literal();const OpcodeInfo* info=nullptr;for(auto& q:isa)if(q.name==op)info=&q;
        must(info&&!info->terminator,"intrinsic requires nonterminating P8 opcode");
        // Source-level intrinsics may only expose ordinary typed values. No
        // arbitrary jumps, frame indexes, region manipulation or stack shuffles.
        static const std::set<O> allowed{O::S_NEW,O::S_ADD,O::S_REMOVE,O::S_MEM,O::S_UNION,O::S_INTERSECT,O::S_DIFF,O::S_SUBSET,O::S_RANGE,
           O::ORD,O::CHR,O::CLONE,O::RC_NEW,O::ARC_NEW,O::GC_NEW,O::CELL_NEW,O::PIN_NEW,O::PIN_INTO,O::PROC_PIPE,O::PROC_TERMINATE,
           O::EVENT_WAIT,O::PROC_SPAWN,O::PROC_WAIT,O::FENCE,O::TASK_ID,O::ACTOR_TRY_TELL,O::ACTOR_TELL,O::ACTOR_RECV,
           O::SESSION_ADVANCE,O::OFFER_CANCEL,O::SELECT_NEW,O::SELECT_AWAIT,O::CMD_BIND,O::RX_FIND,O::RX_ISMATCH};
        must(allowed.contains(info->code),"opcode not exposed through value intrinsic");
        std::vector<std::int64_t> operands;need("(");if(!accept(")")){do{
            if(tok().category==Token::number)operands.push_back(index());else operands.push_back(type_spec());
        }while(accept(","));need(")");}need(";");
        must(operands.size()==operand_count(*info),"intrinsic immediate arity mismatch");intrinsics_[n]={std::move(s),info->code,std::move(operands)};
    }
    void const_decl(){
        auto n=ident();must(!constants_.contains(n)&&!types_.contains(n)&&!routines_.contains(n)&&!intrinsics_.contains(n)&&!globals_.contains(n),"duplicate/conflicting constant");Id t=i32;bool explicit_type=accept(":");if(explicit_type)t=type_spec();need("=");Word bits=0;bool neg=accept("-");
        if(accept("true")||accept("false")){if(explicit_type)same(t,boolean);t=boolean;must(!neg,"boolean cannot be negative");bits=tokens_[pos_-1].text=="true"?1:0;}
        else if(tok().category==Token::string){if(explicit_type)same(t,text_type());t=text_type();must(!neg,"string cannot be negative");must(m_.texts.size()<max_items,"text pool limit");bits=m_.texts.size();m_.texts.push_back(literal());}
        else {bits=number();auto d=type(t);must(integer(d),"integer constant needs integer type");
            if(neg){must(d.kind==Kind::sint&&bits<=(Word{1}<<(d.arg-1)),"constant out of range");bits=(Word{0}-bits)&mask(d.arg);}
            else must(bits<=(d.kind==Kind::sint?mask(d.arg-1):mask(d.arg)),"constant out of range");}
        need(";");constants_[n]={t,bits};
    }
    void global_decl(Variable::Storage st){
        auto n=ident();must(!globals_.contains(n)&&!types_.contains(n)&&!routines_.contains(n)&&!intrinsics_.contains(n)&&!constants_.contains(n),"duplicate/conflicting storage name");need(":");auto t=type_spec();must(scalar(type(t))||type(t).kind==Kind::atomic,"global storage profile requires scalar or atomic");
        auto scalar_t=type(t).kind==Kind::atomic?type(t).arg:t;Word w=0;
        if(accept("=")){bool neg=accept("-");if(accept("true")){same(scalar_t,boolean);must(!neg,"invalid boolean");w=1;}else if(accept("false")){same(scalar_t,boolean);must(!neg,"invalid boolean");}
            else {w=number();auto d=type(scalar_t);must(integer(d),"integer initializer requires integer");
                if(neg){must(d.kind==Kind::sint&&w<=(Word{1}<<(d.arg-1)),"initializer out of range");w=(Word{0}-w)&mask(d.arg);}
                else must(w<=(d.kind==Kind::sint?mask(d.arg-1):mask(d.arg)),"initializer out of range");
            }}
        need(";");auto init=constant_id(t,w);auto& ds=st==Variable::global?m_.globals:st==Variable::tls?m_.tls:m_.tasklocals;
        must(ds.size()<max_items,"storage budget exceeded");globals_[n]={t,static_cast<Id>(ds.size()),st};ds.push_back({t,init});if(st!=Variable::global)feature(8);
    }
public:
    explicit Compiler(std::string_view src):tokens_(lex(src)) {}
    Module compile(){
        bool async=accept("async");need("program");auto name=ident();(void)name;
        std::vector<Id> results;if(accept(":"))results.push_back(type_spec());else if(async)results.push_back(unit());need(";");
        while(!is("begin")&&!is("var")){
            if(accept("type")){type_decl();while(tok().category==Token::identifier&&tok(1).text=="=")type_decl();}
            else if(accept("const")){const_decl();while(tok().category==Token::identifier&&(tok(1).text=="="||tok(1).text==":"))const_decl();}
            else if(accept("global"))global_decl(Variable::global);
            else if(accept("threadvar"))global_decl(Variable::tls);
            else if(accept("taskvar"))global_decl(Variable::task);
            else if(accept("intrinsic"))intrinsic_decl();
            else if(accept("witness"))witness_decl();
            else if(accept("async"))routine_decl(Routine::async);
            else if(accept("generator"))routine_decl(Routine::generator);
            else if(accept("actor"))routine_decl(Routine::actor);
            else if(accept("native"))routine_decl(Routine::native);
            else if(is("function")||is("procedure"))routine_decl(Routine::sync);
            else fail("expected declaration or main block");
        }
        must(forward_.empty(),"unresolved forward declaration");
        current_=static_cast<Id>(m_.functions.size());m_.entry=current_;Function f;f.signature=signature({{},results});f.async=async;if(async)feature(8);m_.functions.push_back(std::move(f));body({},{});need(".");must(tok().category==Token::eof,"trailing source");
        // Verify declaration contracts independently, including unused intrinsics.
        for(const auto& [n,i]:intrinsics_){
            current_=static_cast<Id>(m_.functions.size());Function wrapper;wrapper.signature=signature(i.sig);m_.functions.push_back(std::move(wrapper));
            block_=newblock();for(Id k=0;k<i.sig.params.size();++k)emit(copy(i.sig.params[k])?O::LOD:O::TAK,{0,k});
            if(i.op==O::FENCE&&!i.operands.empty()&&i.operands[0])feature(8192);
            emit(i.op,i.operands);emit(O::RET);(void)n;
        }
        try{verify(m_);}catch(const Error& e){
            std::istringstream in(e.what());std::string a,b,c;Id f=none,bl=none,pc=none;
            if(in>>a>>f>>b>>bl>>c>>pc&&a=="function"&&b=="block"&&c=="instruction"){
                if(auto i=locations_.find({f,bl,pc});i!=locations_.end())throw Diagnostic(i->second.line,i->second.column,std::string("P8Code verification: ")+e.what());
            }
            fail(std::string("P8Code verification: ")+e.what());
        }
        return std::move(m_);
    }
};
inline Module compile(std::string_view source){return Compiler(source).compile();}
inline Bytes compile_object(std::string_view source){return encode(compile(source));}
} // namespace pascalp8
