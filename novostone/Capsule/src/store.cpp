#include <capsule/capsule.hpp>
#include "mulib-sha.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace capsule {
namespace {
struct Fd {
    int n;
    explicit Fd(int fd):n(fd){}
    ~Fd(){if(n>=0)::close(n);}
    Fd(const Fd&)=delete;
    Fd& operator=(const Fd&)=delete;
};

[[noreturn]] void ioerr(std::string_view action) {
    const int error=errno;
    throw Error(std::string(action)+": "+std::error_code(error,std::generic_category()).message());
}

void check_path(const std::filesystem::path& path) {
    if(path.native().find('\0')!=std::string::npos)throw Error("path contains a NUL byte");
}

void sync_fd(int fd,std::string_view action) {
    int result;
    do {result=::fsync(fd);} while(result<0&&errno==EINTR);
    if(result<0)ioerr(action);
}

Bytes read_fd(int fd,std::size_t limit) {
    if(fd<0)ioerr("open");
    struct stat st{};
    if(::fstat(fd,&st)<0)ioerr("stat");
    if(!S_ISREG(st.st_mode)||st.st_size<0||std::uint64_t(st.st_size)>limit)throw Error("not a bounded regular file");
    Bytes out; out.reserve(std::size_t(st.st_size)); char b[8192];
    for(;;){auto n=::read(fd,b,sizeof b);if(n==0)break;if(n<0){if(errno==EINTR)continue;ioerr("read");}
        if(std::size_t(n)>limit-out.size())throw Error("file exceeds limit");
        out.append(b,std::size_t(n));}
    return out;
}
void write_fd(int fd,std::string_view b) {
    constexpr auto max_write=std::size_t(std::numeric_limits<ssize_t>::max());
    while(!b.empty()){
        auto n=::write(fd,b.data(),std::min(b.size(),max_write));
        if(n<0&&errno==EINTR)continue;
        if(n<0)ioerr("write");
        if(n==0)throw Error("write made no progress");
        b.remove_prefix(std::size_t(n));
    }
    sync_fd(fd,"sync file");
}
}
Digest hash(std::string_view bytes) { unsigned char d[32];if(!mulib_sha256(bytes.data(),bytes.size(),d))throw Error("SHA-256 failure");Digest s;const char* h="0123456789abcdef";for(auto b:d){s+=h[b>>4];s+=h[b&15];}return s; }
bool valid_digest(std::string_view s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char x){return (x>='0'&&x<='9')||(x>='a'&&x<='f');});}
Bytes read_file(const std::filesystem::path& p,std::size_t limit){check_path(p);Fd fd(::open(p.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));return read_fd(fd.n,limit);}
void write_file(const std::filesystem::path& p,std::string_view s){check_path(p);Fd fd(::open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600));if(fd.n<0)ioerr("create file");try{write_fd(fd.n,s);}catch(...){::unlink(p.c_str());throw;}}
Store::Store(const std::filesystem::path& p) {
    check_path(p);
    auto path=p;
    // A trailing separator can make the kernel follow a final symlink.
    if(path.has_relative_path()&&!path.has_filename())path=path.parent_path();
    std::error_code ec;
    std::filesystem::create_directories(path,ec);
    if(ec)throw Error("create store root: "+ec.message());
    Fd root(::open(path.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW));
    if(root.n<0)ioerr("open store root");
    if(::mkdirat(root.n,"objects",0700)<0&&errno!=EEXIST)ioerr("create objects");
    // Another constructor may have created the directory without syncing it yet.
    sync_fd(root.n,"sync store root");
    dir_=::openat(root.n,"objects",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);if(dir_<0)ioerr("open objects");
}
Store::~Store(){if(dir_>=0)::close(dir_);}
Bytes Store::get(const Digest& id) const {if(!valid_digest(id))throw Error("invalid digest");Fd fd(::openat(dir_,id.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));auto bytes=read_fd(fd.n,max_blob);if(hash(bytes)!=id)throw Error("object hash mismatch: "+id);return bytes;}
Digest Store::put(std::string_view s) {
    if(s.size()>max_blob)throw Error("blob exceeds limit");
    auto id=hash(s);
    struct stat st{};
    if(::fstatat(dir_,id.c_str(),&st,AT_SYMLINK_NOFOLLOW)==0){
        (void)get(id);
        sync_fd(dir_,"sync object directory");
        return id;
    }
    if(errno!=ENOENT)ioerr("inspect object");
    static std::atomic_uint64_t serial{0};std::string tmp;int fd=-1;
    for(unsigned i=0;i<100;++i){tmp=".tmp-"+std::to_string(::getpid())+"-"+std::to_string(serial++);fd=::openat(dir_,tmp.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);if(fd>=0)break;if(errno!=EEXIST)ioerr("create temporary object");}
    if(fd<0)throw Error("temporary object collision");
    Fd f(fd);
    try {
        write_fd(f.n,s);
        if(::linkat(dir_,tmp.c_str(),dir_,id.c_str(),0)<0){
            if(errno!=EEXIST)ioerr("publish object");
            (void)get(id);
        }
        if(::unlinkat(dir_,tmp.c_str(),0)<0)ioerr("remove temporary object");
    }
    catch(...){::unlinkat(dir_,tmp.c_str(),0);throw;}
    sync_fd(dir_,"sync object directory");
    return id;
}
}
