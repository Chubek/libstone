#pragma once
#include "Replay.hpp"
#include <chrono>
#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
namespace Henpeck::ChickenML {

struct Module {
    std::string interpreter="python3";
    std::string runtime;  // trusted chickenml.py
    std::string parser;   // trusted Shiba30 standardml parser
    std::string source;   // user's ChickenML program
    std::string entry="main";
    unsigned timeout_ms=20000;
    unsigned fuel=200000;
};
namespace detail {
struct Child {
    pid_t pid=-1;int fd=-1;bool reaped=false;
    ~Child(){
        if(fd!=-1)close(fd);
        if(pid>0&&!reaped){
            // Terminate the dedicated child process group, including parser.
            kill(-pid,SIGKILL);kill(pid,SIGKILL);
            int status=0;while(waitpid(pid,&status,0)<0&&errno==EINTR){}
        }
    }
};
struct WriteEnd {
    int fd=-1;
    ~WriteEnd(){if(fd!=-1)close(fd);}
    void finish(){if(fd!=-1){close(fd);fd=-1;}}
};
struct SpawnConfig {
    posix_spawn_file_actions_t actions{};
    posix_spawnattr_t attributes{};
    bool actions_ready=false,attr_ready=false;
    SpawnConfig(){
        proof::require(posix_spawn_file_actions_init(&actions)==0,"ChickenML spawn actions failed");actions_ready=true;
        if(posix_spawnattr_init(&attributes)!=0){posix_spawn_file_actions_destroy(&actions);actions_ready=false;throw proof::Error("ChickenML spawn attributes failed");}
        attr_ready=true;
    }
    ~SpawnConfig(){if(attr_ready)posix_spawnattr_destroy(&attributes);if(actions_ready)posix_spawn_file_actions_destroy(&actions);}
    SpawnConfig(const SpawnConfig&)=delete;
};
inline std::string run(const Module& m,std::string flag,std::string_view input,std::size_t output_limit){
    proof::require(!m.runtime.empty()&&!m.parser.empty()&&!m.source.empty()&&!m.interpreter.empty(),"missing ChickenML host path");
    proof::bounded(m.timeout_ms>0&&m.timeout_ms<=60000,"ChickenML timeout limit");
    proof::bounded(m.fuel>0&&m.fuel<=200000,"ChickenML fuel limit");
    proof::bounded(input.size()<=snapshot_bytes,"ChickenML process input limit");
    std::vector<std::string> args{m.interpreter,m.runtime,"--parser",m.parser,flag,"--entry",m.entry,
        "--fuel",std::to_string(m.fuel),"--",m.source};
    std::vector<char*> argv;
    for(auto& a:args){proof::require(a.size()<=4096&&a.find('\0')==std::string::npos,"invalid ChickenML argument");argv.push_back(a.data());}
    argv.push_back(nullptr);
    // Goal and presentation bytes are sent on stdin, not via argv. A private,
    // automatically removed input file avoids SIGPIPE and write/read deadlocks.
    struct CloseFile {void operator()(std::FILE* file)const{std::fclose(file);}};
    std::unique_ptr<std::FILE,CloseFile> request(std::tmpfile());
    proof::require(bool(request),"cannot create ChickenML request file");
    proof::require((input.empty() || std::fwrite(input.data(),1,input.size(),request.get())==input.size()) &&
                   std::fflush(request.get())==0,"cannot write ChickenML request");
    proof::require(std::fseek(request.get(), 0, SEEK_SET) == 0, "cannot rewind ChickenML request");
    const auto request_fd=fileno(request.get());
    proof::require(request_fd>STDERR_FILENO&&fcntl(request_fd,F_SETFD,FD_CLOEXEC)==0,"cannot configure ChickenML request file");
    int fds[2];
    if(pipe(fds)!=0)throw proof::Error("cannot create ChickenML output pipe");
    Child child;child.fd=fds[0];WriteEnd output{fds[1]};
    proof::require(fds[0]>STDERR_FILENO&&fds[1]>STDERR_FILENO,"ChickenML requires open standard streams");
    proof::require(fcntl(fds[0],F_SETFD,FD_CLOEXEC)==0&&fcntl(fds[1],F_SETFD,FD_CLOEXEC)==0&&
        fcntl(fds[0],F_SETFL,O_NONBLOCK)==0,"cannot configure ChickenML pipe");
    SpawnConfig config;
    proof::require(posix_spawn_file_actions_adddup2(&config.actions,request_fd,STDIN_FILENO)==0&&
        posix_spawn_file_actions_adddup2(&config.actions,fds[1],STDOUT_FILENO)==0&&
        posix_spawn_file_actions_addclose(&config.actions,request_fd)==0&&
        posix_spawn_file_actions_addclose(&config.actions,fds[0])==0&&
        posix_spawn_file_actions_addclose(&config.actions,fds[1])==0,"cannot configure ChickenML actions");
    proof::require(posix_spawnattr_setpgroup(&config.attributes,0)==0&&
        posix_spawnattr_setflags(&config.attributes,POSIX_SPAWN_SETPGROUP)==0,"cannot configure ChickenML process group");
    pid_t pid=-1;
    // posix_spawnp avoids running non-async-signal-safe C++ in a forked child.
    if(posix_spawnp(&pid,argv[0],&config.actions,&config.attributes,argv.data(),environ)!=0)
        throw proof::Error("cannot start ChickenML");
    child.pid=pid;output.finish();
    auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(m.timeout_ms);
    std::string out;
    bool eof=false;int status=0;
    while(true){
        const auto now = std::chrono::steady_clock::now();
        proof::bounded(now < deadline, "ChickenML host timeout");
        if(!eof){
            // Wait for either bytes or EOF. Re-poll after each successful
            // read so a busy producer cannot defer the deadline check.
            pollfd pfd{child.fd, POLLIN, 0};
            const auto wait = std::chrono::ceil<std::chrono::milliseconds>(deadline - now).count();
            const int ready = poll(&pfd, 1, static_cast<int>(wait));
            if (ready < 0 && errno == EINTR) continue;
            proof::require(ready >= 0, "ChickenML output poll failed");
            if (ready == 0) continue;
            char buffer[4096];ssize_t n=read(child.fd,buffer,sizeof buffer);
            if(n>0){
                proof::bounded(static_cast<std::size_t>(n)<=output_limit-out.size(),"ChickenML process output limit");
                out.append(buffer,static_cast<std::size_t>(n));
            }else if(n==0)eof=true;
            else if(errno!=EINTR&&errno!=EAGAIN&&errno!=EWOULDBLOCK)throw proof::Error("ChickenML output read failed");
        }
        // Keep the child PID unreaped until stdout has closed, so timeout
        // cleanup cannot target an unrelated reused PID.
        if(eof){
            auto waited=waitpid(child.pid,&status,WNOHANG);
            if(waited==child.pid){child.reaped=true;break;}
            if(waited<0&&errno==ECHILD){child.reaped=true;throw proof::Error("ChickenML child was externally reaped");}
            if(waited<0&&errno!=EINTR)throw proof::Error("ChickenML wait failed");
            // stdout may close before the interpreter exits.
            (void)poll(nullptr, 0, 1);
        }
    }
    proof::require(WIFEXITED(status)&&WEXITSTATUS(status)==0,"ChickenML interpreter failed");
    return out;
}
inline std::string plan(const Module& m,const GoalSnapshot& snap,proof::Limits limits){
    auto input = encode_snapshot(snap, std::min(snapshot_bytes, limits.bytes));
    return run(m,"--snapshot-stdin",input,std::min(plan_bytes, limits.bytes));
}
}
inline proof::Tactic module_tactic(Module module){
    return [module=std::move(module)](const proof::Theory& t,const proof::Judgment& j,const proof::Policy& p,proof::Limits l){
        proof::Budget budget(l);t.validate(j,budget);
        return replay(t,j,detail::plan(module,snapshot(j,l),l),p,l);
    };
}
} // namespace Henpeck::ChickenML
#endif
