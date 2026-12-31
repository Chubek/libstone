#include <archcompute/compute.hpp>
#include <stdexcept>
#ifdef __linux__
#include <archcompute/kdev.h>
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <unistd.h>
namespace archcompute {
namespace {
struct State{int fd=-1;~State(){if(fd>=0)::close(fd);}};
}
Provider kernel_device(Resource r,const std::string& path){
    r.kind=AC_VIRTUAL;r.access=AC_KERNEL_DRIVER;validate_resource(r);
    auto s=std::make_shared<State>();s->fd=::open(path.c_str(),O_RDWR|O_CLOEXEC|O_NOFOLLOW);
    if(s->fd<0)throw std::runtime_error("cannot open authorized ArchCompute device");
    struct stat status{};ac_kdev_caps caps{};
    if(fstat(s->fd,&status)||!S_ISCHR(status.st_mode)||ioctl(s->fd,AC_KDEV_CAPS,&caps)||
       caps.version!=AC_KDEV_VERSION||caps.reserved||!caps.max_words||caps.max_words>AC_KDEV_MAX_WORDS||
       (caps.operations&~AC_KDEV_OPS))throw std::runtime_error("not a compatible ArchCompute kernel device");
    r.type_mask&=AC_TYPE_BIT(AC_U32);r.op_mask&=caps.operations;
    r.max_words=std::min<std::uint64_t>(r.max_words,caps.max_words);validate_resource(r);
    return {r,[s,r](Type t,Op op,std::span<const Word> a,std::span<const Word> b,std::span<Word> out){
        if(!supports(r,t,op)||a.empty()||a.size()>capacity(r,op)||(op==AC_SUM?(!b.empty()||out.size()!=1):(a.size()!=b.size()||a.size()!=out.size())))throw std::invalid_argument("invalid kernel device dispatch");
        ac_kdev_request request{};request.version=AC_KDEV_VERSION;request.operation=op;request.count=static_cast<__u32>(a.size());
        std::copy(a.begin(),a.end(),request.a);std::copy(b.begin(),b.end(),request.b);
        if(ioctl(s->fd,AC_KDEV_EXEC,&request)||request.version!=AC_KDEV_VERSION||request.operation!=static_cast<__u32>(op)||
           request.count!=a.size()||request.output_count!=out.size())throw std::runtime_error("kernel compute dispatch failed");
        std::copy_n(request.out,out.size(),out.begin());
    }};
}
}
#else
namespace archcompute {
Provider kernel_device(Resource,const std::string&){throw std::runtime_error("Linux kernel device provider unavailable");}
}
#endif
