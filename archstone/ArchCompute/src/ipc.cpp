#include <archcompute/compute.hpp>
#include <stdexcept>
#ifdef ARCHCOMPUTE_IPCTK
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include <IPCtk.hpp>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <fcntl.h>
#include <poll.h>
#include <mutex>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
namespace archcompute {
namespace {
using FD=ipctk::runtime::FdHandle;
using Clock=std::chrono::steady_clock;
constexpr Word magic=0x31435041u; // APC1 on the wire, little endian
constexpr std::size_t frame_limit=1u<<20;
constexpr std::size_t max_requests_hard=100000;
using Header=std::array<Word,6>; // magic, sequence, type, op, count, status
[[noreturn]] void fail(const char* s){throw std::runtime_error(s);}
FD duplicate(int fd){
    if(fd<0)fail("invalid IPC descriptor");
    auto n=::fcntl(fd,F_DUPFD_CLOEXEC,3);if(n<0)fail("IPC descriptor duplication failed");
    FD out(n);auto flags=::fcntl(n,F_GETFL);if(flags<0||::fcntl(n,F_SETFL,flags|O_NONBLOCK)<0)fail("IPC nonblocking failed");
    return out;
}
ssize_t safe_write(int fd,const void* p,std::size_t count){
    // Avoid terminating the embedding application on a closed pipe. Restore the
    // thread's mask and consume only a SIGPIPE caused by this failed write.
    sigset_t set,old,pending;sigemptyset(&set);sigaddset(&set,SIGPIPE);
    if(pthread_sigmask(SIG_BLOCK,&set,&old))fail("SIGPIPE mask failed");
    bool had=sigpending(&pending)==0&&sigismember(&pending,SIGPIPE);
    auto n=::write(fd,p,count);int saved=errno;
    if(n<0&&saved==EPIPE&&!had){
        sigset_t now;if(sigpending(&now)==0&&sigismember(&now,SIGPIPE)){int sig=0;sigwait(&set,&sig);}
    }
    pthread_sigmask(SIG_SETMASK,&old,nullptr);errno=saved;return n;
}
bool io(int fd,std::span<std::byte> bytes,bool write,Clock::time_point deadline,bool eof_ok=false){
    std::size_t at=0;
    while(at<bytes.size()){
        auto ms=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-Clock::now()).count();
        if(ms<=0)fail("IPC timeout");
        pollfd p{fd,static_cast<short>(write?POLLOUT:POLLIN),0};
        int r=::poll(&p,1,static_cast<int>(std::min<std::int64_t>(INT_MAX,ms)));
        if(r<0&&errno==EINTR)continue;
        if(r==0)fail("IPC timeout");
        if(r<0||(p.revents&POLLNVAL))fail("IPC poll failed");
        auto n=write?safe_write(fd,bytes.data()+at,bytes.size()-at) : ::read(fd,bytes.data()+at,bytes.size()-at);
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n==0){if(!write&&!at&&eof_ok)return false;fail("IPC truncated frame");}
        if(n<0)fail("IPC transport failed");
        at+=static_cast<std::size_t>(n);
    }return true;
}
void send_words(int fd,std::span<const Word> words,Clock::time_point deadline){
    if(words.size()>frame_limit)fail("IPC frame limit");
    std::vector<std::byte> b(words.size()*4);
    for(std::size_t i=0;i<words.size();++i)for(unsigned j=0;j<4;++j)b[i*4+j]=std::byte((words[i]>>(j*8))&255);
    io(fd,b,true,deadline);
}
bool recv_words(int fd,std::span<Word> words,Clock::time_point deadline,bool eof_ok=false){
    if(words.size()>frame_limit)fail("IPC frame limit");
    std::vector<std::byte> b(words.size()*4);
    if(!io(fd,b,false,deadline,eof_ok))return false;
    for(std::size_t i=0;i<words.size();++i){Word n=0;for(unsigned j=0;j<4;++j)n|=Word(std::to_integer<unsigned>(b[i*4+j]))<<(j*8);words[i]=n;}
    return true;
}
struct Connection{
    std::mutex mutex;
    FD read,write;
    std::chrono::milliseconds timeout;
    Word seq=0;bool failed=false;
    Connection(int r,int w,int ms):read(duplicate(r)),write(duplicate(w)),timeout(ms){
        if(ms<1||ms>600000)fail("invalid IPC timeout");
    }
    Header response(Word type,Word op,std::size_t count,Clock::time_point until){
        Header h{};recv_words(read.get(),h,until);
        if(h[0]!=magic||h[1]!=seq||h[2]!=type||h[3]!=op||h[4]!=count||h[5])fail("IPC response rejected");
        return h;
    }
};
}
bool ipc_available() noexcept{return true;}
Provider ipc_provider(Resource r,int rd,int wr,int timeout){
    r.kind=AC_REMOTE;r.access=AC_REMOTE_ACCESS;validate_resource(r);
    auto c=std::make_shared<Connection>(rd,wr,timeout);
    auto until=Clock::now()+c->timeout;Header h{magic,0,0,0,0,0};send_words(c->write.get(),h,until);
    c->response(0,0,6,until);std::array<Word,6> caps{};recv_words(c->read.get(),caps,until);
    r.type_mask&=caps[0];r.op_mask&=caps[1];
    r.max_words=std::min<std::uint64_t>({r.max_words,caps[2],frame_limit});
    r.memory_bytes=std::min(r.memory_bytes,std::uint64_t(caps[3])|(std::uint64_t(caps[4])<<32));
    if(caps[5]!=1)fail("IPC protocol version mismatch");
    validate_resource(r);auto resource=r;
    return {std::move(r),[c,resource](Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
        std::lock_guard lock(c->mutex);
        if(c->failed||c->seq==UINT32_MAX||!supports(resource,t,op)||a.empty()||a.size()>capacity(resource,op)||
          (op==AC_SUM?(!b.empty()||out.size()!=1):(b.size()!=a.size()||out.size()!=a.size())))fail("invalid IPC dispatch");
        try{
            auto until=Clock::now()+c->timeout;
            Header h{magic,++c->seq,Word(t),Word(op),Word(a.size()),0};
            send_words(c->write.get(),h,until);send_words(c->write.get(),a,until);
            if(!b.empty())send_words(c->write.get(),b,until);
            c->response(t,op,out.size(),until);recv_words(c->read.get(),out,until);
        }catch(...){c->failed=true;throw;}
    }};
}
void ipc_serve(int rd,int wr,Provider p,std::size_t max_requests,int timeout){
    if(!max_requests||max_requests>max_requests_hard||!p.execute)fail("invalid IPC service limits");
    validate_resource(p.resource);
    Connection c(rd,wr,timeout);auto until=Clock::now()+c.timeout;
    Header h{};if(!recv_words(c.read.get(),h,until,true))return;
    if(h!=Header{magic,0,0,0,0,0})fail("expected IPC handshake");
    send_words(c.write.get(),Header{magic,0,0,0,6,0},until);
    auto& r=p.resource;std::array<Word,6> caps{Word(r.type_mask),Word(r.op_mask),Word(std::min<std::uint64_t>(r.max_words,frame_limit)),Word(r.memory_bytes),Word(r.memory_bytes>>32),1};
    send_words(c.write.get(),caps,until);
    for(std::size_t n=0;n<max_requests;++n){
        until=Clock::now()+c.timeout;if(!recv_words(c.read.get(),h,until,true))return;
        if(h[0]!=magic||h[1]!=++c.seq||h[5]!=0||h[2]<AC_U32||h[2]>AC_F32||h[3]<AC_ADD||h[3]>AC_SUM||
           !h[4]||h[4]>frame_limit||h[4]>capacity(r,static_cast<Op>(h[3]))||!supports(r,static_cast<Type>(h[2]),static_cast<Op>(h[3])))fail("invalid IPC request");
        auto t=static_cast<Type>(h[2]);auto op=static_cast<Op>(h[3]);
        Words a(h[4]),b(op==AC_SUM?0:h[4]),out(op==AC_SUM?1:h[4]);
        recv_words(c.read.get(),a,until);if(!b.empty())recv_words(c.read.get(),b,until);
        try{p.execute(t,op,a,b,out);}catch(...){send_words(c.write.get(),Header{magic,c.seq,h[2],h[3],0,1},until);return;}
        send_words(c.write.get(),Header{magic,c.seq,h[2],h[3],Word(out.size()),0},until);
        send_words(c.write.get(),out,until);
    }
}
}
#else
namespace archcompute {
bool ipc_available() noexcept{return false;}
Provider ipc_provider(Resource,int,int,int){throw std::runtime_error("IPCtk provider not built on this platform");}
void ipc_serve(int,int,Provider,std::size_t,int){throw std::runtime_error("IPCtk provider not built on this platform");}
}
#endif
