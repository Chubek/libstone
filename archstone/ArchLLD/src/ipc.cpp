#include <archlld/ipc.hpp>
#include <archlld/ipc.h>
#include "abi_internal.hpp"
#include <algorithm>
#include <array>
#include <climits>
#include <optional>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>
#ifdef ARCHLLD_WITH_IPCTK
#include <IPCtk.hpp>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/stat.h>
#endif

namespace archlld::ipc {
#ifdef ARCHLLD_WITH_IPCTK
namespace {
constexpr std::size_t hard_frame=64u<<20, header_size=28, max_string=1u<<20;
void require(bool ok,const char* msg){ if(!ok) throw std::runtime_error(msg); }
void validate(const Limits& l){
    require(l.max_frame>=128&&l.max_frame<=hard_frame,"invalid IPC frame budget");
    require(l.max_inputs>0&&l.max_inputs<=4096,"invalid IPC input budget");
    require(l.max_requests>0&&l.max_requests<=100000,"invalid IPC request budget");
    require(l.timeout.count()>0&&l.timeout.count()<=600000,"invalid IPC timeout");
}
struct Writer {
    std::size_t max; Bytes b;
    explicit Writer(std::size_t limit):max(limit){}
    void space(std::size_t n){require(n<=max-b.size(),"IPC frame limit");}
    template<class T> void num(T n){
        space(sizeof(T));for(unsigned i=0;i<sizeof(T);++i){b.push_back(static_cast<std::uint8_t>(n));n>>=8;}
    }
    void raw(const void* ptr,std::size_t n){
        space(n);if(n){require(ptr!=nullptr,"null IPC payload");auto p=static_cast<const std::uint8_t*>(ptr);b.insert(b.end(),p,p+n);}
    }
    void blob(const void* p,std::size_t n){require(n<=UINT32_MAX,"IPC field too large");num<std::uint32_t>(static_cast<std::uint32_t>(n));raw(p,n);}
    void bytes(const Bytes& data){blob(data.data(),data.size());}
    void str(const std::string& s){blob(s.data(),s.size());}
};
struct Reader {
    const Bytes& b;std::size_t i=0;
    template<class T> T num(){
        require(sizeof(T)<=b.size()-i,"short IPC field");
        T n=0;for(unsigned j=0;j<sizeof(T);++j)n|=static_cast<T>(static_cast<T>(b[i++])<<(8*j));return n;
    }
    std::pair<const std::uint8_t*,std::size_t> blob(std::size_t max){
        const auto n=num<std::uint32_t>();require(n<=max&&n<=b.size()-i,"invalid IPC blob length");
        const auto* p=b.data()+i;i+=n;return {p,n};
    }
    Bytes bytes(std::size_t max){auto [p,n]=blob(max);return Bytes(p,p+n);}
    std::string str(std::size_t max,bool c_string=true){
        auto [p,n]=blob(max);if(c_string&&n)require(!std::memchr(p,0,n),"embedded nul in IPC text");
        return std::string(reinterpret_cast<const char*>(p),n);
    }
    void end(){require(i==b.size(),"trailing IPC data");}
};
bool valid_operation(std::uint32_t n){return n<=static_cast<unsigned>(Operation::session_restore);}
bool session_operation(Operation op){return static_cast<unsigned>(op)>=static_cast<unsigned>(Operation::session_link);}
bool valid_name(std::string_view name){
    if(name.empty()||name.size()>128||name=="."||name=="..")return false;
    return std::all_of(name.begin(),name.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-';});
}
void validate_request(const Request& req,const Limits& limits){
    require(valid_operation(static_cast<std::uint32_t>(req.operation)),"unknown IPC operation");
    require(req.inputs.size()<=limits.max_inputs,"too many IPC inputs");
    for(auto& input:req.inputs){
        require(!input.name.empty()&&input.name.size()<=4096&&input.name.find('\0')==std::string::npos,"invalid logical input name");
    }
    require(req.format.size()<=128&&req.format.find('\0')==std::string::npos,"invalid IPC format");
    require(req.entry.size()<=4096&&req.entry.find('\0')==std::string::npos,"invalid IPC entry symbol");
    require(req.proof.find('\0')==std::string::npos,"invalid IPC proof NUL");
    switch(req.operation){
        case Operation::ping: require(req.inputs.empty(),"ping requires no inputs");break;
        case Operation::inspect: case Operation::virtual_load: case Operation::verify:
            require(req.inputs.size()==1,"operation requires one input");break;
        case Operation::link: case Operation::session_link: require(!req.inputs.empty()&&!req.entry.empty(),"link requires input and entry");break;
        case Operation::session_history: case Operation::session_compare: case Operation::session_fork: case Operation::session_restore:
            require(req.inputs.empty(),"session metadata command requires no inputs");break;
    }
    if(req.operation!=Operation::verify)require(req.proof.empty(),"unexpected IPC proof");
    if(req.operation!=Operation::inspect&&req.operation!=Operation::virtual_load)require(req.format.empty(),"unexpected IPC format");
    if(!session_operation(req.operation)){
        require(req.session_name.empty()&&!req.revision&&!req.other_revision&&!req.expected_revision,"unexpected IPC session metadata");
        return;
    }
    if(req.operation==Operation::session_compare){
        require(req.session_name.empty()&&req.revision&&req.other_revision&&!req.expected_revision,"invalid compare metadata");
    }else{
        require(valid_name(req.session_name),"invalid logical session name");
        require(!req.other_revision,"unexpected second revision");
        if(req.operation==Operation::session_fork||req.operation==Operation::session_restore)require(req.revision!=0,"missing revision");
        else require(req.revision==0,"unexpected revision");
        if(req.operation!=Operation::session_restore)require(req.expected_revision==0,"unexpected expected revision");
    }
}
Bytes encode_request(const Request& req,const Limits& l){
    validate_request(req,l);Writer w(l.max_frame);
    w.num<std::uint32_t>(static_cast<std::uint32_t>(req.inputs.size()));
    for(auto& i:req.inputs){w.str(i.name);w.bytes(i.bytes);}
    w.str(req.format);w.num<std::uint64_t>(req.base);w.str(req.entry);
    w.num<std::uint32_t>((req.collect?1u:0u)|(req.relocatable?2u:0u)|(req.proof_required?4u:0u));
    w.str(req.proof);
    if(session_operation(req.operation)){w.str(req.session_name);w.num<std::uint64_t>(req.revision);w.num<std::uint64_t>(req.other_revision);w.num<std::uint64_t>(req.expected_revision);}
    return std::move(w.b);
}
Request decode_request(Operation op,const Bytes& data,const Limits& l){
    Reader r{data};Request req;req.operation=op;
    const auto count=r.num<std::uint32_t>();require(count<=l.max_inputs,"too many IPC inputs");
    req.inputs.reserve(count);
    for(std::uint32_t i=0;i<count;++i)req.inputs.push_back({r.str(4096),r.bytes(l.max_frame)});
    req.format=r.str(128);req.base=r.num<std::uint64_t>();req.entry=r.str(4096);
    auto flags=r.num<std::uint32_t>();require((flags&~7u)==0,"invalid IPC option flags");
    req.collect=(flags&1)!=0;req.relocatable=(flags&2)!=0;req.proof_required=(flags&4)!=0;
    req.proof=r.str(l.max_frame);
    if(session_operation(op)){req.session_name=r.str(128);req.revision=r.num<std::uint64_t>();req.other_revision=r.num<std::uint64_t>();req.expected_revision=r.num<std::uint64_t>();}
    r.end();validate_request(req,l);return req;
}
Bytes encode_response(const Response& response,const Limits& l){
    Writer w(l.max_frame);w.str(response.error);w.bytes(response.image);w.str(response.report);
    w.str(response.proofs);w.str(response.dot);w.bytes(response.gbin);return std::move(w.b);
}
Response decode_response(std::uint64_t id,Status status,const Bytes& data,const Limits& l){
    Reader r{data};Response res;res.id=id;res.status=status;
    res.error=r.str(max_string);res.image=r.bytes(l.max_frame);res.report=r.str(l.max_frame,false);
    res.proofs=r.str(l.max_frame,false);res.dot=r.str(l.max_frame,false);res.gbin=r.bytes(l.max_frame);r.end();
    if(status==Status::ok)require(res.error.empty(),"IPC success has error text");
    else require(res.image.empty()&&res.report.empty()&&res.proofs.empty()&&res.dot.empty()&&res.gbin.empty(),"IPC failure has result fields");
    return res;
}
Response failure(std::uint64_t id,Status status,std::string error,const Limits& limits){
    Response r;r.id=id;r.status=status;
    const auto bound=std::min({max_string,limits.max_frame-24,error.size()});
    r.error=error.substr(0,bound);return r;
}
Response dispatch(archlld_context* context,archlld_session* session,const Request& req,std::uint64_t id,const Limits& limits){
    if(req.operation==Operation::ping){Response res;res.id=id;res.status=Status::ok;res.report="{\"protocol\":1,\"transport\":\"IPCtk pipes\"}";return res;}
    if(!limits.allow_link&&(req.operation==Operation::link||req.operation==Operation::session_link||req.operation==Operation::session_fork||req.operation==Operation::session_restore))
        return failure(id,Status::denied,"link/session mutation disabled by service owner",limits);
    if(session_operation(req.operation)&&!session)
        return failure(id,Status::denied,"session store disabled by service owner",limits);
    if(!context)return failure(id,Status::failed,"missing service context",limits);
    std::vector<archlld_input> inputs;inputs.reserve(req.inputs.size());
    for(auto& item:req.inputs)inputs.push_back({item.name.c_str(),item.bytes.data(),item.bytes.size()});
    archlld_result* output=nullptr;
    auto opts=archlld_default_options();opts.entry=req.entry.c_str();opts.base=req.base;
    opts.collect=req.collect;opts.relocatable=req.relocatable;opts.proof_required=req.proof_required;
    int code=-1;
    switch(req.operation){
        case Operation::inspect: code=archlld_inspect(context,&inputs[0],req.format.empty()?nullptr:req.format.c_str(),&output);break;
        case Operation::link: code=archlld_link(context,inputs.data(),inputs.size(),&opts,&output);break;
        case Operation::virtual_load: code=archlld_virtual_load(context,&inputs[0],req.format.empty()?nullptr:req.format.c_str(),req.base,&output);break;
        case Operation::verify: code=archlld_verify(context,&inputs[0],req.proof.c_str());break;
        case Operation::session_link:code=archlld_session_link(context,session,req.session_name.c_str(),inputs.data(),inputs.size(),&opts,&output);break;
        case Operation::session_history:code=archlld_session_history(context,session,req.session_name.c_str(),&output);break;
        case Operation::session_compare:code=archlld_session_compare(context,session,req.revision,req.other_revision,&output);break;
        case Operation::session_fork:code=archlld_session_fork(context,session,req.session_name.c_str(),req.revision);break;
        case Operation::session_restore:code=archlld_session_restore(context,session,req.session_name.c_str(),req.expected_revision,req.revision);break;
        case Operation::ping: break;
    }
    std::unique_ptr<archlld_result,decltype(&archlld_result_free)> owned(output,archlld_result_free);
    if(code!=0)return failure(id,Status::failed,archlld_error(context),limits);
    Response result;result.id=id;result.status=Status::ok;
    if(!output){
        result.report=req.operation==Operation::verify?"{\"verified\":true}":
                      "{\"committed\":true}";
        return result;
    }
    std::size_t image_size=0,graph_size=0;
    const auto* image=archlld_result_bytes(output,&image_size);const auto* graph=archlld_result_gbin(output,&graph_size);
    const auto* report=archlld_result_report(output);const auto* proofs=archlld_result_proofs(output);const auto* dot=archlld_result_dot(output);
    std::size_t remaining=limits.max_frame-24;
    auto fit=[&](std::size_t n){if(n>remaining)return false;remaining-=n;return true;};
    if(!fit(image_size)||!fit(graph_size)||!fit(std::strlen(report))||!fit(std::strlen(proofs))||!fit(std::strlen(dot)))
        return failure(id,Status::limit,"result exceeds IPC reply budget",limits);
    if(image_size)result.image.assign(image,image+image_size);
    if(graph_size)result.gbin.assign(graph,graph+graph_size);
    result.report=report;result.proofs=proofs;result.dot=dot;return result;
}
}

namespace {
using Handle=ipctk::runtime::FdHandle;
using Clock=std::chrono::steady_clock;
void init_fd(int fd,bool read_end){
    struct stat s{};require(::fstat(fd,&s)==0&&S_ISFIFO(s.st_mode),"IPC endpoint must be a pipe");
    const int flags=::fcntl(fd,F_GETFL);require(flags>=0&&(flags&O_ACCMODE)==(read_end?O_RDONLY:O_WRONLY),"wrong IPC pipe direction");
    require(::fcntl(fd,F_SETFL,flags|O_NONBLOCK)==0,"cannot configure IPC pipe");
    const int descriptor=::fcntl(fd,F_GETFD);require(descriptor>=0&&::fcntl(fd,F_SETFD,descriptor|FD_CLOEXEC)==0,"cannot protect IPC descriptor");
}
// Suppress only the SIGPIPE generated by this thread's pipe write; never
// install a process-global signal disposition or consume an older signal.
ssize_t safe_write(int fd,const void* p,std::size_t n){
    sigset_t mask,previous,pending;
    sigemptyset(&mask);sigaddset(&mask,SIGPIPE);
    if(pthread_sigmask(SIG_BLOCK,&mask,&previous)!=0)throw std::runtime_error("cannot block SIGPIPE");
    bool had_pending=false;if(sigpending(&pending)==0)had_pending=sigismember(&pending,SIGPIPE)==1;
    const auto result=::write(fd,p,n);const int saved=errno;
    if(result<0&&saved==EPIPE&&!had_pending&&sigpending(&pending)==0&&sigismember(&pending,SIGPIPE)==1){int caught=0;(void)::sigwait(&mask,&caught);}
    (void)pthread_sigmask(SIG_SETMASK,&previous,nullptr);errno=saved;return result;
}
void wait_fd(int fd,short events,Clock::time_point deadline,const std::stop_token& stop){
    for(;;){
        require(!stop.stop_requested(),"IPC cancelled");
        const auto now=Clock::now();require(now<deadline,"IPC deadline exceeded");
        auto millis=std::chrono::ceil<std::chrono::milliseconds>(deadline-now).count();
        if(stop.stop_possible())millis=std::min<decltype(millis)>(millis,50);
        pollfd p{fd,events,0};const int outcome=::poll(&p,1,static_cast<int>(std::min<decltype(millis)>(millis,INT_MAX)));
        if(outcome<0){if(errno==EINTR)continue;throw std::runtime_error("IPC poll failed");}
        if(!outcome)continue;
        require(!(p.revents&POLLNVAL),"IPC descriptor invalid");
        if(p.revents&(events|POLLERR|POLLHUP))return;
    }
}
// Return false only on EOF before reading the first byte of a new frame.
bool read_exact(int fd,std::uint8_t* out,std::size_t n,Clock::time_point deadline,const std::stop_token& stop,bool clean_eof){
    std::size_t offset=0;
    while(offset<n){
        wait_fd(fd,POLLIN,deadline,stop);
        const auto got=::read(fd,out+offset,n-offset);
        if(got<0){if(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK)continue;throw std::runtime_error("IPC read failed");}
        if(got==0){if(offset==0&&clean_eof)return false;throw std::runtime_error("truncated IPC frame");}
        offset+=static_cast<std::size_t>(got);
    }
    return true;
}
void write_exact(int fd,const std::uint8_t* data,std::size_t n,Clock::time_point deadline,const std::stop_token& stop){
    std::size_t offset=0;
    while(offset<n){
        wait_fd(fd,POLLOUT,deadline,stop);
        const auto count=safe_write(fd,data+offset,n-offset);
        if(count<0){if(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK)continue;throw std::runtime_error("IPC peer closed or write failed");}
        require(count>0,"IPC write made no progress");offset+=static_cast<std::size_t>(count);
    }
}
enum class Kind:std::uint16_t { request=1, reply=2 };
struct Frame{Kind kind;Operation op;std::uint64_t id;Status status;Bytes data;};
Bytes header(const Frame& f){
    Writer w(header_size);constexpr char magic[]="ALLD";w.raw(magic,4);w.num<std::uint16_t>(protocol_version);
    w.num<std::uint16_t>(static_cast<std::uint16_t>(f.kind));w.num<std::uint32_t>(static_cast<std::uint32_t>(f.op));w.num<std::uint64_t>(f.id);
    w.num<std::uint32_t>(static_cast<std::uint32_t>(f.status));w.num<std::uint32_t>(static_cast<std::uint32_t>(f.data.size()));
    return std::move(w.b);
}
void send_frame(int fd,const Frame& f,Clock::time_point deadline,const std::stop_token& stop){
    auto h=header(f);write_exact(fd,h.data(),h.size(),deadline,stop);
    write_exact(fd,f.data.data(),f.data.size(),deadline,stop);
}
std::optional<Frame> receive_frame(int fd,const Limits& limits,Clock::time_point deadline,const std::stop_token& stop,bool eof){
    Bytes h(header_size);if(!read_exact(fd,h.data(),h.size(),deadline,stop,eof))return std::nullopt;
    require(std::memcmp(h.data(),"ALLD",4)==0,"invalid IPC magic");
    Reader r{h,4};require(r.num<std::uint16_t>()==protocol_version,"unsupported IPC protocol version");
    const auto kind=r.num<std::uint16_t>();require(kind==1||kind==2,"invalid IPC frame kind");
    const auto op=r.num<std::uint32_t>();require(valid_operation(op),"invalid IPC operation");
    const auto id=r.num<std::uint64_t>();require(id>0,"invalid IPC request ID");
    const auto status=r.num<std::uint32_t>();require(status<=static_cast<unsigned>(Status::limit),"invalid IPC status");
    const auto length=r.num<std::uint32_t>();require(length<=limits.max_frame,"IPC frame exceeds budget");
    Frame f{static_cast<Kind>(kind),static_cast<Operation>(op),id,static_cast<Status>(status),Bytes(length)};
    read_exact(fd,f.data.data(),f.data.size(),deadline,stop,false);return f;
}
}
struct Channel::Impl{
    Handle in,out;Limits limit;
    Impl(Handle r,Handle w,Limits l):in(std::move(r)),out(std::move(w)),limit(l){validate(limit);init_fd(in.get(),true);init_fd(out.get(),false);}
};
bool available() noexcept{return true;}
Channel::Channel() noexcept=default;Channel::~Channel()=default;
Channel::Channel(Channel&&) noexcept=default;Channel& Channel::operator=(Channel&&) noexcept=default;
Channel::Channel(std::unique_ptr<Impl> p) noexcept:impl_(std::move(p)){}
Channel Channel::adopt(int read_fd,int write_fd,Limits l){
    require(read_fd>=0&&write_fd>=0&&read_fd!=write_fd,"IPC requires distinct pipe descriptors");
    Handle r{read_fd},w{write_fd};return Channel(std::make_unique<Impl>(std::move(r),std::move(w),l));
}
Pair make_pair(Limits l){
    validate(l);ipctk::runtime::PipePair requests,replies;
    require(ipctk::runtime::open_pipe(requests).is_ok(),"IPCtk request pipe failed");
    require(ipctk::runtime::open_pipe(replies).is_ok(),"IPCtk reply pipe failed");
    Channel c(std::make_unique<Channel::Impl>(std::move(replies.read_end),std::move(requests.write_end),l));
    Channel s(std::make_unique<Channel::Impl>(std::move(requests.read_end),std::move(replies.write_end),l));
    return {std::move(c),std::move(s)};
}
bool Channel::is_open()const noexcept{return bool(impl_);}
int Channel::read_fd()const noexcept{return impl_?impl_->in.get():-1;}
int Channel::write_fd()const noexcept{return impl_?impl_->out.get():-1;}
void Channel::close()noexcept{impl_.reset();}
const Limits& Channel::limits()const{require(is_open(),"IPC channel closed");return impl_->limit;}
Response Client::call(const Request& req,std::stop_token stop){
    require(channel_.is_open(),"IPC channel closed");
    const auto& limits=channel_.limits();require(next_<=limits.max_requests,"IPC request budget exhausted");
    auto data=encode_request(req,limits); // reject oversized requests without consuming an ID
    const auto id=next_++;const auto deadline=Clock::now()+limits.timeout;
    try{
        send_frame(channel_.write_fd(),{Kind::request,req.operation,id,Status::ok,std::move(data)},deadline,stop);
        auto result=receive_frame(channel_.read_fd(),limits,deadline,stop,false);
        require(result&&result->kind==Kind::reply&&result->id==id&&result->op==req.operation,"IPC response mismatch");
        return decode_response(id,result->status,result->data,limits);
    }catch(...){channel_.close();throw;}
}
bool Service::serve_one(std::stop_token stop){
    if(!channel_.is_open())return false;
    const auto limits=channel_.limits();
    if(served_>=limits.max_requests||stop.stop_requested()){channel_.close();return false;}
    try{
        auto frame=receive_frame(channel_.read_fd(),limits,Clock::now()+limits.timeout,stop,true);
        if(!frame){channel_.close();return false;}
        require(frame->kind==Kind::request&&frame->status==Status::ok&&frame->id==last_+1,"invalid or replayed IPC request");
        last_=frame->id;++served_;
        Response res;
        try{
            const auto req=decode_request(frame->op,frame->data,limits);
            res=dispatch(context_,session_,req,frame->id,limits);
        }catch(const std::exception& e){res=failure(frame->id,Status::malformed,e.what(),limits);}
        auto reply=encode_response(res,limits);
        send_frame(channel_.write_fd(),{Kind::reply,frame->op,frame->id,res.status,std::move(reply)},Clock::now()+limits.timeout,stop);
        return true;
    }catch(...){channel_.close();if(stop.stop_requested())return false;throw;}
}
void Service::run(std::stop_token stop){while(serve_one(stop)){}}
#else
struct Channel::Impl{};
bool available()noexcept{return false;}
Channel::Channel()noexcept=default;Channel::~Channel()=default;Channel::Channel(Channel&&)noexcept=default;
Channel& Channel::operator=(Channel&&)noexcept=default;
Channel::Channel(std::unique_ptr<Impl> p)noexcept:impl_(std::move(p)){}
Channel Channel::adopt(int,int,Limits){throw std::runtime_error("IPCtk transport unavailable in this build");}
Pair make_pair(Limits){throw std::runtime_error("IPCtk transport unavailable in this build");}
bool Channel::is_open()const noexcept{return false;}
int Channel::read_fd()const noexcept{return -1;}
int Channel::write_fd()const noexcept{return -1;}
void Channel::close()noexcept{}
const Limits& Channel::limits()const{throw std::runtime_error("IPCtk transport unavailable in this build");}
Response Client::call(const Request&,std::stop_token){throw std::runtime_error("IPCtk transport unavailable in this build");}
bool Service::serve_one(std::stop_token){throw std::runtime_error("IPCtk transport unavailable in this build");}
void Service::run(std::stop_token){throw std::runtime_error("IPCtk transport unavailable in this build");}
#endif
}

struct archlld_ipc_channel {
    archlld::ipc::Channel channel;
    archlld::ipc::Client client;
    std::string error;
    explicit archlld_ipc_channel(archlld::ipc::Channel c):channel(std::move(c)),client(channel){}
};
namespace {
archlld::ipc::Limits ipc_limits(const archlld_ipc_limits* in){
    archlld::ipc::Limits out;
    if(in){out.max_frame=in->max_frame;out.max_inputs=in->max_inputs;out.max_requests=in->max_requests;
        out.timeout=std::chrono::milliseconds(in->timeout_ms);out.allow_link=in->allow_link!=0;}
    return out;
}
template<class F> int ipc_call(archlld_ipc_channel* c,F fn)noexcept{
    if(!c)return -1;
    try{c->error.clear();fn();return 0;}
    catch(const std::exception& e){try{c->error=e.what();}catch(...){}return -1;}
    catch(...){try{c->error="unhandled IPC exception";}catch(...){}return -1;}
}
std::string_view bounded_cstr(const char* x,std::size_t max){
    if(!x)return {};
    std::size_t n=0;while(n<=max&&x[n])++n;
    if(n>max)throw std::runtime_error("IPC text limit");
    return {x,n};
}
int ipc_request_impl(archlld_ipc_channel* c,int op,const archlld_input* inputs,size_t count,const archlld_options* opts,
                     const char* format,const char* proof,const char* name,uint64_t revision,uint64_t other_revision,uint64_t expected_revision,bool session,archlld_result** out){
    if(out)*out=nullptr;
    return ipc_call(c,[&]{
        if(!out||(session?(op<5||op>9):(op<0||op>4))||(!inputs&&count))throw std::runtime_error("invalid IPC request");
        const auto& limits=c->channel.limits();
        if(count>limits.max_inputs)throw std::runtime_error("IPC input limit");
        archlld::ipc::Request req;req.operation=static_cast<archlld::ipc::Operation>(op);
        std::size_t remaining=limits.max_frame;
        for(std::size_t i=0;i<count;++i){
            auto& in=inputs[i];if(!in.name||(!in.data&&in.size)||in.size>remaining)throw std::runtime_error("invalid IPC input");
            remaining-=in.size;archlld::ipc::Object object;object.name=bounded_cstr(in.name,4096);
            if(in.size)object.bytes.assign(in.data,in.data+in.size);
            req.inputs.push_back(std::move(object));
        }
        req.format=bounded_cstr(format,128);req.proof=bounded_cstr(proof,limits.max_frame);
        req.session_name=bounded_cstr(name,128);req.revision=revision;req.other_revision=other_revision;req.expected_revision=expected_revision;
        if(opts){
            if(opts->abi_version!=ARCHLLD_ABI_VERSION)throw std::runtime_error("unknown IPC options ABI");
            req.entry=bounded_cstr(opts->entry,4096);req.base=opts->base;req.collect=opts->collect!=0;
            req.relocatable=opts->relocatable!=0;req.proof_required=opts->proof_required!=0;
        }
        auto res=c->client.call(req);if(res.status!=archlld::ipc::Status::ok)throw std::runtime_error(res.error);
        auto result=std::make_unique<archlld_result>();result->bytes=std::move(res.image);result->report=std::move(res.report);
        result->proofs=std::move(res.proofs);result->dot=std::move(res.dot);result->gbin=std::move(res.gbin);*out=result.release();
    });
}
}
extern "C" {
int archlld_ipc_available(void){return archlld::ipc::available();}
archlld_ipc_limits archlld_ipc_default_limits(void){auto l=archlld::ipc::Limits{};return {l.max_frame,l.max_inputs,l.max_requests,static_cast<uint32_t>(l.timeout.count()),l.allow_link};}
int archlld_ipc_pair(const archlld_ipc_limits* l,archlld_ipc_channel** client,archlld_ipc_channel** server){
    if(client)*client=nullptr;
    if(server)*server=nullptr;
    if(!client||!server||client==server)return -1;
    try{auto p=archlld::ipc::make_pair(ipc_limits(l));auto c=std::make_unique<archlld_ipc_channel>(std::move(p.client));
        auto s=std::make_unique<archlld_ipc_channel>(std::move(p.server));*client=c.release();*server=s.release();return 0;
    }catch(...){return -1;}
}
archlld_ipc_channel* archlld_ipc_adopt(int r,int w,const archlld_ipc_limits* l){
    try{return new archlld_ipc_channel(archlld::ipc::Channel::adopt(r,w,ipc_limits(l)));}catch(...){return nullptr;}
}
int archlld_ipc_read_fd(const archlld_ipc_channel* c){return c?c->channel.read_fd():-1;}
int archlld_ipc_write_fd(const archlld_ipc_channel* c){return c?c->channel.write_fd():-1;}
void archlld_ipc_close(archlld_ipc_channel* c){delete c;}
const char* archlld_ipc_error(const archlld_ipc_channel* c){return c?c->error.c_str():"null IPC channel";}
int archlld_ipc_serve(archlld_ipc_channel* c,archlld_context* ctx){
    return archlld_ipc_serve_session(c,ctx,nullptr);
}
int archlld_ipc_serve_session(archlld_ipc_channel* c,archlld_context* ctx,archlld_session* session){
    return ipc_call(c,[&]{if(!ctx)throw std::runtime_error("missing IPC service context");archlld::ipc::Service service(c->channel,ctx,session);service.run();});
}
int archlld_ipc_request(archlld_ipc_channel* c,int op,const archlld_input* inputs,size_t count,const archlld_options* opts,
                        const char* format,const char* proof,archlld_result** out){
    return ipc_request_impl(c,op,inputs,count,opts,format,proof,nullptr,0,0,0,false,out);
}
int archlld_ipc_session_request(archlld_ipc_channel* c,int op,const archlld_input* inputs,size_t count,const archlld_options* opts,
                                const char* name,uint64_t revision,uint64_t other_revision,uint64_t expected_revision,archlld_result** out){
    return ipc_request_impl(c,op,inputs,count,opts,nullptr,nullptr,name,revision,other_revision,expected_revision,true,out);
}
}
