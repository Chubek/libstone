#include "../provider_internal.hpp"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace shiba30::frontend {
namespace {
using detail::require;
struct fd {
    int value=-1;
    fd()=default;
    explicit fd(int x):value(x){}
    fd(const fd&)=delete; fd&operator=(const fd&)=delete;
    fd(fd&& x) noexcept:value(std::exchange(x.value,-1)){}
    fd&operator=(fd&& x) noexcept {if(this!=&x){reset();value=std::exchange(x.value,-1);}return *this;}
    ~fd(){reset();}
    void reset(){if(value>=0){close(value);value=-1;}}
};
void check_system(int code,const char *op) {
    if(code)throw std::runtime_error(std::string(op)+": "+std::strerror(code));
}
fd safe_fd(int d) {
    if(d<0)check_system(errno,"open descriptor");
    fd original(d);
    // Keep stdio descriptors distinct even if the embedding host closed one.
    fd out(fcntl(original.value,F_DUPFD_CLOEXEC,3));
    if(out.value<0)check_system(errno,"duplicate descriptor");
    return out;
}
struct pipe_pair {fd read,write;};
pipe_pair make_pipe() {
    int p[2];
    if(pipe(p)<0)check_system(errno,"pipe");
    // RAII both original ends before first possible division failure.
    fd first(p[0]),second(p[1]);
    return {safe_fd(std::exchange(first.value,-1)),safe_fd(std::exchange(second.value,-1))};
}
void nonblocking(int d) {
    int flags=fcntl(d,F_GETFL);
    if(flags<0 || fcntl(d,F_SETFL,flags|O_NONBLOCK)<0)check_system(errno,"nonblocking pipe");
}
struct actions {
    posix_spawn_file_actions_t value{};
    actions(){check_system(posix_spawn_file_actions_init(&value),"spawn actions");}
    ~actions(){posix_spawn_file_actions_destroy(&value);}
    void dup(int from,int to){check_system(posix_spawn_file_actions_adddup2(&value,from,to),"spawn dup2");}
};
struct attributes {
    posix_spawnattr_t value{};
    attributes(){
        check_system(posix_spawnattr_init(&value),"spawn attributes");
        try {
            check_system(posix_spawnattr_setpgroup(&value,0),"spawn group");
            check_system(posix_spawnattr_setflags(&value,POSIX_SPAWN_SETPGROUP),"spawn flags");
        } catch(...) {posix_spawnattr_destroy(&value);throw;}
    }
    ~attributes(){posix_spawnattr_destroy(&value);}
};
struct child {
    pid_t pid=-1;
    ~child(){
        if(pid<=0)return;
        // The group belongs to the unreaped child; descendants sharing it
        // are terminated too. Trusted executables may escape this group.
        kill(-pid,SIGKILL);
        kill(pid,SIGKILL);
        while(waitpid(pid,nullptr,0)<0&&errno==EINTR){}
    }
};
std::string safe_message(std::string_view s) {
    // Limit error payload and neutralize NUL/non-UTF8/control bytes.
    std::string out;
    for(unsigned char c:s.substr(0,2048)) {
        if(c>=32&&c<=126)out+=static_cast<char>(c);
        else if(c=='\n'||c=='\t')out+=' ';
        else out+='?';
    }
    return out;
}
std::string run_process(const std::vector<std::string>& argv,std::string_view source,
                        const provider_limits &limits) {
    auto close_file=[](FILE *f){if(f)fclose(f);};
    std::unique_ptr<FILE,decltype(close_file)> input(tmpfile(),close_file);
    if(!input)check_system(errno,"temporary parser input");
    if((!source.empty()&&fwrite(source.data(),1,source.size(),input.get())!=source.size())||
       fflush(input.get())!=0||fseek(input.get(),0,SEEK_SET)!=0)
        throw std::runtime_error("could not write parser input");
    // Duplicate existing file, do not transfer the FILE's ownership.
    fd in(fcntl(fileno(input.get()),F_DUPFD_CLOEXEC,3));
    if(in.value<0)check_system(errno,"duplicate parser input");
    auto out=make_pipe(),err=make_pipe();
    nonblocking(out.read.value);nonblocking(err.read.value);
    actions f;f.dup(in.value,STDIN_FILENO);f.dup(out.write.value,STDOUT_FILENO);
    f.dup(err.write.value,STDERR_FILENO);
    // All pipe ends and duplicated input have close-on-exec. tmpfile's
    // own descriptor must not survive either.
    if(fileno(input.get())>2)check_system(posix_spawn_file_actions_addclose(&f.value,fileno(input.get())),
                              "spawn close input");
    attributes a;
    std::vector<char*> args;args.reserve(argv.size()+1);
    for(const auto &s:argv)args.push_back(const_cast<char*>(s.c_str()));
    args.push_back(nullptr);
    child process;
    pid_t spawned=-1;
    check_system(posix_spawnp(&spawned,args.front(),&f.value,&a.value,args.data(),environ),"launch parser");
    process.pid=spawned;
    out.write.reset();err.write.reset();in.reset();input.reset();
    std::string bytes,diagnostics;
    const auto deadline=std::chrono::steady_clock::now()+limits.timeout;
    auto time_left=[&]() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline-std::chrono::steady_clock::now()).count();
    };
    auto drain=[&](fd &read,std::string &dest,std::size_t cap) {
        char buffer[8192];
        while(read.value>=0) {
            if(time_left()<=0)throw std::runtime_error("parser timed out");
            const auto n=::read(read.value,buffer,sizeof buffer);
            if(n>0) {
                if(static_cast<std::size_t>(n)>cap-dest.size())
                    throw std::runtime_error("parser output limit exceeded");
                dest.append(buffer,static_cast<std::size_t>(n));
            } else if(n==0){read.reset();return;}
            else if(errno==EAGAIN||errno==EWOULDBLOCK)return;
            else if(errno!=EINTR)check_system(errno,"read parser pipe");
        }
    };
    int status=0;
    for(;;) {
        auto left=time_left();
        if(left<=0)throw std::runtime_error("parser timed out");
        if(out.read.value<0&&err.read.value<0) {
            const auto waited=waitpid(process.pid,&status,WNOHANG);
            if(waited==process.pid){process.pid=-1;break;}
            if(waited<0&&errno!=EINTR){const int e=errno;if(e==ECHILD)process.pid=-1;check_system(e,"wait for parser");}
        }
        pollfd descriptors[2]{{out.read.value,POLLIN|POLLHUP|POLLERR,0},
                              {err.read.value,POLLIN|POLLHUP|POLLERR,0}};
        int n=poll(descriptors,2,static_cast<int>(std::min<long long>(left,50)));
        if(n<0){if(errno==EINTR)continue;check_system(errno,"poll parser pipes");}
        if(descriptors[0].revents)drain(out.read,bytes,limits.output_bytes);
        if(descriptors[1].revents)drain(err.read,diagnostics,std::min<std::size_t>(limits.output_bytes,1u<<20));
    }
    if(!WIFEXITED(status)||WEXITSTATUS(status)!=0) {
        const auto result=WIFEXITED(status)?"status "+std::to_string(WEXITSTATUS(status)):
            WIFSIGNALED(status)?"signal "+std::to_string(WTERMSIG(status)):"unknown status";
        throw detail::parse_error("parser failed ("+result+")"+
            (diagnostics.empty()?"":": "+safe_message(diagnostics)),0);
    }
    return bytes;
}
std::vector<std::string_view> split(std::string_view s,char delimiter,std::size_t limit) {
    std::vector<std::string_view> fields;
    for(;;) {
        auto off=s.find(delimiter);
        require(fields.size()<limit,"wire field count exceeds limit");
        fields.push_back(s.substr(0,off));
        if(off==s.npos)return fields;
        s.remove_prefix(off+1);
    }
}
std::size_t number(std::string_view s) {
    std::size_t n{};
    auto [end,error]=std::from_chars(s.data(),s.data()+s.size(),n);
    require(!s.empty()&&error==std::errc{}&&end==s.data()+s.size(),"invalid wire integer");
    return n;
}
int digit(char c) {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
std::string decode_hex(std::string_view s) {
    if(s=="-")return {};
    require(!s.empty()&&s.size()%2==0,"invalid wire text encoding");
    std::string out;out.reserve(s.size()/2);
    for(std::size_t i=0;i<s.size();i+=2) {
        auto a=digit(s[i]),b=digit(s[i+1]);
        require(a>=0&&b>=0,"invalid wire hexadecimal digit");
        out+=static_cast<char>((a<<4)|b);
    }
    return out;
}
detail::parsed_trees decode(std::string_view bytes,const provider_limits &limits) {
    detail::parsed_trees result;
    auto line=[&](){
        const auto n=bytes.find('\n');
        require(n!=bytes.npos,"unterminated SHIBA30-TREE/1 record");
        auto s=bytes.substr(0,n);bytes.remove_prefix(n+1);return s;
    };
    require(line()=="SHIBA30-TREE/1","unknown parser output protocol");
    auto decode_section=[&](std::string_view name,detail::tree &tree){
        require(line()==name,"missing tree section");
        while(true){
            auto fields=split(line(),'\t',6);
            if(fields.size()==2&&fields[0]=="R"){
                require(!tree.empty()&&number(fields[1])==tree.size()-1,"invalid root index");
                break;
            }
            require(fields.size()==6&&fields[0]=="N","malformed node record");
            require(tree.size()<limits.nodes,"parser node limit exceeded");
            detail::node n{std::string(fields[1]),decode_hex(fields[4]),number(fields[2]),number(fields[3]),{}};
            if(fields[5]!="-") {
                auto children=split(fields[5],',',tree.size());
                require(children.size()<=tree.size(),"too many children in node");
                for(auto child:children)n.children.push_back(number(child));
            }
            tree.push_back(std::move(n));
        }
    };
    decode_section("AST",result.ast);
    if(!bytes.empty())decode_section("CST",result.cst);
    require(bytes.empty(),"trailing bytes in parser protocol");
    return result;
}
 } // namespace

std::string detail::run_provider_process(const std::vector<std::string>& argv,std::string_view input,
                                         const provider_limits& limits) {
    detail::check_limits(limits);
    require(!argv.empty()&&argv.size()<=128&&!argv.front().empty(),"provider executable required");
    for(const auto& arg:argv)require(arg.size()<=4096&&!detail::has_nul(arg),"invalid provider argv");
    require(input.size()<=limits.input_bytes,"provider input limit exceeded");
    return run_process(argv,input,limits);
}
detail::parsed_trees detail::decode_provider_tree(std::string_view bytes,const provider_limits& limits){
    return decode(bytes,limits);
}

provider_install process_parser(std::string name,std::vector<std::string> argv,
                                provider_limits limits) {
    detail::check_limits(limits);
    require(!argv.empty()&&argv.size()<=128&&!argv.front().empty(),"parser executable required");
    for(const auto &s:argv)require(s.size()<=4096&&!detail::has_nul(s),"invalid parser argv");
    return detail::installer(std::move(name),limits,
        [argv=std::move(argv)](std::string_view input,const provider_limits& actual_limits){
            return decode(run_process(argv,input,actual_limits),actual_limits);
        }, SH_ALLOW_EXTERNAL);
}
}
