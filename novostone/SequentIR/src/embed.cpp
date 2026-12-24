#include "sequentir/embed.h"
#include "sequentir/ir.hpp"
#include <sstream>
#include <cstring>
struct seq_context {
    std::map<std::string,seq_native> natives;
    std::map<std::string,std::pair<seq_foreign,void*>> foreign;
    std::string error;
    seq_sink sink=nullptr;void* user=nullptr;
    sequentir::Memory memory;
};
namespace {
using namespace sequentir;
// Error reporting must itself never allow an allocation failure to escape a C ABI.
void set_error(seq_context* c,const char* message) noexcept {
    try { c->error=message; } catch (...) { c->error.clear(); }
}
int emit(seq_sink sink,void* user,const std::string& s){if(!sink||sink(user,s.data(),s.size()))throw Error("output sink rejected data");return 0;}
std::pair<std::string,std::string> split(const std::string& s){auto n=s.find('\n');if(n==std::string::npos)throw Error("expected first line followed by input");return {s.substr(0,n),s.substr(n+1)};}
std::uint64_t number(const std::string& s){std::size_t n=0;if(s.empty()||s.find_first_not_of("0123456789")!=std::string::npos)throw Error("expected unsigned integer");auto v=std::stoull(s,&n);if(n!=s.size())throw Error("invalid number");return v;}
std::string core(seq_context& ctx,const std::string& op,const std::string& input){
    if(op=="version")return "1";
    if(op=="libraries"){std::string out;for(const auto& kv:ctx.natives)out+=kv.first+"\n";return out;}
    if(op=="layout"){auto l=layout(Type::parse(input));return std::to_string(l.size)+" "+std::to_string(l.alignment);}
    if(op=="memory.allocate"){auto n=number(input);if(n>SIZE_MAX)throw Error("allocation size overflow");return std::to_string(ctx.memory.allocate(static_cast<std::size_t>(n)));}
    if(op=="memory.release"){ctx.memory.release(number(input));return "released";}
    if(op=="memory.used")return std::to_string(ctx.memory.used());
    if(op=="memory.read"||op=="memory.write"){
        auto parts=split(input);std::istringstream is(parts.first);std::string id,off,extra;is>>id>>off;if(is>>extra)throw Error("expected region offset");auto n=number(off);if(n>SIZE_MAX)throw Error("offset overflow");
        if(op=="memory.write"){ctx.memory.write(number(id),static_cast<std::size_t>(n),{parts.second.begin(),parts.second.end()});return "written";}
        auto count=number(parts.second);if(count>SIZE_MAX)throw Error("read overflow");auto bytes=ctx.memory.read(number(id),static_cast<std::size_t>(n),static_cast<std::size_t>(count));return {bytes.begin(),bytes.end()};
    }
    if(op=="function"){
        auto parts=split(input);auto p=parse(parts.second);auto canonical=serialize(p);
        if(parts.first.empty())throw Error("missing function name");
        std::istringstream in(canonical);std::string line, result;bool active=false;
        while(std::getline(in,line)){
            if(line.rfind("func ",0)==0){std::istringstream fields(line);std::string keyword,name;fields>>keyword>>name;active=name==parts.first;}
            if(active)result+=line+"\n";
            if(line=="end"&&active)return result;
        }
        throw Error("unknown function "+parts.first);
    }
    if(op=="compile"||op=="schedule"||op=="run"){
        auto parts=split(input);auto p=parse(parts.second);
        if(op=="run"){std::istringstream is(parts.first);std::string fn,arg;is>>fn;std::vector<std::uint32_t> args;while(is>>arg)args.push_back(Operand{arg}.number());return std::to_string(evaluate(p,fn,args,1000000,[&](const External& ext,const std::vector<std::uint32_t>& operands){
                auto it=ctx.foreign.find(ext.name);if(it==ctx.foreign.end())throw Error("unbound external "+ext.name);
                std::uint32_t result=0;if(it->second.first(it->second.second,operands.data(),operands.size(),&result))throw Error("foreign call failed: "+ext.name);return result;
            }));}
        auto t=target(parts.first);auto b=backend(parts.first);
        if(op=="compile")return compile(p,*t,*b);
        auto s=schedule(p,*t);b->allocate(p,s);std::ostringstream o;
        for(const auto& f:s)for(const auto& j:f.second){o<<f.first<<'/'<<j.first<<" slots="<<j.second.slot_count<<':';for(auto i:j.second.order)o<<' '<<i;o<<'\n';}
        return o.str();
    }
    auto p=parse(input);
    if(op=="verify")return "verified";
    if(op=="serialize")return serialize(p);
    if(op=="analyze")return analyze(p).json();
    if(op=="rewrite"){fold_constants(p);return serialize(p);}
    if(op=="symbols"){std::string s;for(const auto& f:p.functions)s+=f.name+"\n";return s;}
    if(op=="externals"){std::string s;for(const auto& e:p.externals)s+=e.name+" "+e.c_symbol+" "+e.python_module+"."+e.python_symbol+"\n";return s;}
    if(op=="cfg"){std::string s;for(const auto& f:p.functions)for(const auto& j:f.joins){s+=f.name+"/"+j.name;if(j.exit.kind!=Transfer::Kind::ret)s+=" -> "+j.exit.yes.target;if(j.exit.kind==Transfer::Kind::branch)s+=" | "+j.exit.no.target;s+="\n";}return s;}
    if(op=="resources"){auto a=analyze(p);return std::to_string(a.linear)+" linear, "+std::to_string(a.affine)+" affine";}
    throw Error("unknown core operation "+op);
}
}
extern "C" {
unsigned seq_version(void){return SEQ_ABI_VERSION;}
seq_context* seq_create(void){try{auto c=std::make_unique<seq_context>();if(seq_register_stdlib(c.get()))return nullptr;return c.release();}catch(...){return nullptr;}}
void seq_destroy(seq_context* c){delete c;}
const char* seq_error(const seq_context* c){return c?c->error.c_str():"null context";}
int seq_register(seq_context* c,const char* n,seq_native fn){if(!c)return 1;try{c->error.clear();if(!n||!*n||!fn||!c->natives.emplace(n,fn).second)throw Error("invalid or duplicate native registration");return 0;}catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"native registration exception");return 1;}}
int seq_bind_foreign(seq_context* c,const char* name,seq_foreign fn,void* user){
    if(!c)return 1;
    try{c->error.clear();if(!name||!*name||!fn||!c->foreign.emplace(name,std::make_pair(fn,user)).second)throw Error("invalid or duplicate foreign binding");return 0;}
    catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"foreign binding exception");return 1;}
}
int seq_invoke(seq_context* c,const char* n,const char* input,seq_sink sink,void* user){
    if(!c)return 1;
    try{c->error.clear();if(!n||!input||!sink)throw Error("invalid invocation");auto it=c->natives.find(n);if(it==c->natives.end())throw Error("unknown native "+std::string(n));int status=it->second(c,input,sink,user);if(status&&c->error.empty())c->error="native extension failed";return status;}
    catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"native exception");return 1;}
}
int seq_core(seq_context* c,const char* op,const char* input,seq_sink sink,void* user){if(!c)return 1;try{c->error.clear();if(!op||!input||!sink)throw Error("invalid core request");return emit(sink,user,core(*c,op,input));}catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"core exception");return 1;}}
int seq_memory_write(seq_context* c,uint64_t region,size_t offset,const void* bytes,size_t length){
    if(!c)return 1;
    try{
        c->error.clear();
        if(!bytes&&length)throw Error("invalid memory write bytes");
        std::vector<unsigned char> data;
        if(length){auto p=static_cast<const unsigned char*>(bytes);data.assign(p,p+length);}
        c->memory.write(region,offset,data);
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"memory write exception");return 1;}
}
int seq_memory_read(seq_context* c,uint64_t region,size_t offset,size_t length,seq_sink sink,void* user){
    if(!c)return 1;
    try{
        c->error.clear();
        if(!sink)throw Error("invalid memory read sink");
        auto bytes=c->memory.read(region,offset,length);
        const char* data=bytes.empty()?"":reinterpret_cast<const char*>(bytes.data());
        if(sink(user,data,bytes.size()))throw Error("output sink rejected data");
        return 0;
    }catch(const std::exception& e){set_error(c,e.what());return 1;}catch(...){set_error(c,"memory read exception");return 1;}
}
void seq_set_sink(seq_context* c,seq_sink sink,void* user){if(c){c->sink=sink;c->user=user;}}
int seq_send(seq_context* c,const char* s,size_t n){
    if(!c)return 1;
    c->error.clear();
    if(!c->sink||(!s&&n)){set_error(c,"no configured sink or invalid bytes");return 1;}
    try{
        // A zero-length send still supplies a valid pointer to the callback.
        int status=c->sink(c->user,s?s:"",n);
        if(status&&c->error.empty())set_error(c,"output sink rejected data");
        return status;
    }catch(...){set_error(c,"sink exception");return 1;}
}
}
