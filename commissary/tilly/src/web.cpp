#include "ccamr/ccamr.hpp"
#include "web.hpp"

#define MULIB_FILESERVER_POSIX
#include "mulib-fileserver.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <list>
#include <poll.h>
#include <set>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

namespace {
using ccamr::Value;
using Args = std::span<const Value>;
constexpr size_t request_limit = 2 * 1024 * 1024;
constexpr size_t worker_limit = 16;
struct Fd {
    int value;
    explicit Fd(int fd) : value(fd) {}
    Fd(const Fd&) = delete;
    ~Fd() { close(); }
    void close() { if (value >= 0) ::close(std::exchange(value,-1)); }
};
struct Message : mulib_http_message_t {
    Message() : mulib_http_message_t{} {}
    ~Message() { mulib_http_message_free(this); }
};
struct Route {
    ccamr::State& state;
    std::string type, body;
    Value handler;
    bool use_target;
    unsigned status;
};
struct Website {
    mulib_webframework_t router{};
    std::list<Route> routes;
    int root = -1;
    const char* log = nullptr;
    Website() { mulib_webframework_init(&router,256); }
    ~Website() { mulib_webframework_free(&router); }
};
Website website;
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

[[noreturn]] void fail(const char* operation) {
    throw std::system_error(errno,std::generic_category(),operation);
}

std::string_view string_arg(Args args,size_t i) {
    if (i >= args.size() || !args[i].as_string()) throw std::runtime_error("expected web string");
    return *args[i].as_string();
}

const char* text_arg(Args args,size_t i) {
    auto text = string_arg(args,i);
    if (text.find('\0') != text.npos) throw std::runtime_error("NUL in web metadata");
    return text.data();
}

int64_t int_arg(Args args,size_t i) {
    if (i >= args.size() || !args[i].is_integer()) throw std::runtime_error("expected web integer");
    return std::get<int64_t>(args[i].storage());
}

mulib_http_result reply(mulib_http_message_t* out,unsigned status,std::string_view text) {
    return mulib_webframework_reply(out,status,"text/plain; charset=utf-8",text.data(),text.size());
}

mulib_http_result route_reply(void* user,const mulib_http_message_t* req,mulib_http_message_t* out) {
    const auto& route = *static_cast<Route*>(user);
    try {
        if (route.handler.is_nil())
            return mulib_webframework_reply(out,route.status,route.type.c_str(),route.body.data(),route.body.size());
        const Value input = route.use_target ? Value(req->target) :
            Value(std::string_view(req->body_length ? reinterpret_cast<const char*>(req->body) : "",req->body_length));
        const auto result = ccamr::native_seams::call_value(route.state,route.handler,Args(&input,1),{});
        if (result.empty() || !result.front().as_string()) throw std::runtime_error("handler must return a string");
        const auto& body = *result.front().as_string();
        return mulib_webframework_reply(out,route.status,route.type.c_str(),body.data(),body.size());
    } catch (const std::exception& e) {
        std::cerr << "Tilly HTTP handler: " << e.what() << '\n';
        return reply(out,500,"Internal Server Error\n");
    }
}

Value add_route(ccamr::State& state,Args args,ccamr::Span) {
    const char* method = text_arg(args,0);
    const char* path = text_arg(args,1);
    const char* type = text_arg(args,2);
    auto status = int_arg(args,3);
    const auto body = string_arg(args,4);
    Message validation;
    if (mulib_webframework_reply(&validation,status,type,body.data(),body.size()) != MULIB_HTTP_OK)
        throw std::runtime_error("invalid route response metadata");
    auto& route = website.routes.emplace_back(Route{state,type,std::string(body),args[5],
                                                   string_arg(args,6)=="target",static_cast<unsigned>(status)});
    if (mulib_webframework_route(&website.router,method,path,route_reply,&route) != MULIB_HTTP_OK) {
        website.routes.pop_back();
        throw std::runtime_error("invalid, duplicate, or excessive HTTP route");
    }
    return {};
}

const char* mime_type(std::string_view path) {
    const auto dot = path.rfind('.');
    const auto ext = dot == path.npos ? std::string_view{} : path.substr(dot);
    if (ext==".html" || ext==".htm") return "text/html; charset=utf-8";
    if (ext==".css") return "text/css; charset=utf-8";
    if (ext==".js" || ext==".mjs") return "text/javascript; charset=utf-8";
    if (ext==".json") return "application/json";
    if (ext==".txt") return "text/plain; charset=utf-8";
    if (ext==".svg") return "image/svg+xml";
    if (ext==".png") return "image/png";
    if (ext==".jpg" || ext==".jpeg") return "image/jpeg";
    if (ext==".webp") return "image/webp";
    if (ext==".ico") return "image/x-icon";
    if (ext==".woff2") return "font/woff2";
    return "application/octet-stream";
}

bool route_exists(const mulib_http_message_t& req) {
    std::string_view path(req.target);
    path = path.substr(0,path.find('?'));
    std::string_view method(req.method);
    for (size_t i=0;i<website.router.count;++i) {
        const auto& route=website.router.routes[i];
        if (path==route.path && (method==route.method || (method=="HEAD" && std::string_view(route.method)=="GET")))
            return true;
    }
    return false;
}

void send_response(int fd,Message& response,bool head) {
    std::vector<mulib_http_header_t> headers;
    for (size_t i=0;i<response.header_count;++i) headers.push_back(response.headers[i]);
    char name[]="Connection", value[]="close";
    headers.push_back({name,value});
    auto borrowed=static_cast<mulib_http_message_t&>(response);
    borrowed.headers=headers.data();
    borrowed.header_count=headers.size();
    unsigned char* wire=nullptr;
    size_t length=0;
    mulib_http_options_t options{};
    if (head) {
        options.flags=MULIB_HTTP_HEAD_RESPONSE;
        borrowed.body=nullptr;
        borrowed.body_length=0;
    }
    if (mulib_http_serialize(&borrowed,&options,&wire,&length)!=MULIB_HTTP_OK) throw std::runtime_error("cannot serialize HTTP response");
    std::unique_ptr<unsigned char,decltype(&std::free)> owner(wire,std::free);
    for (size_t sent=0;sent<length;) {
        const auto n=send(fd,wire+sent,length-sent,0);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) break;
        sent+=static_cast<size_t>(n);
    }
}

void handle_client(int fd) {
    Message request, response;
    const mulib_http_options_t options{16384,64,1024*1024,0};
    std::string wire;
    mulib_http_result parsed=MULIB_HTTP_MORE;
    char buffer[8192];
    while (parsed==MULIB_HTTP_MORE && wire.size()<request_limit) {
        const auto n=recv(fd,buffer,std::min(sizeof(buffer),request_limit-wire.size()),0);
        if (n<0 && errno==EINTR) continue;
        if (n<=0 && wire.empty()) return;
        if (n<=0) { parsed=MULIB_HTTP_INVALID; break; }
        wire.append(buffer,n);
        parsed=mulib_http_parse(wire.data(),wire.size(),0,&options,&request,nullptr);
    }
    if (parsed!=MULIB_HTTP_OK) {
        const bool large=parsed==MULIB_HTTP_LIMIT || parsed==MULIB_HTTP_MORE;
        if (reply(&response,large ? 413 : 400,large ? "Request too large\n" : "Bad Request\n")==MULIB_HTTP_OK)
            send_response(fd,response,false);
        return;
    }
    mulib_http_result result;
    if (website.root>=0 && !route_exists(request)) {
        char* path=nullptr;
        mulib_fileserver_path(request.target,nullptr,&path);
        std::unique_ptr<char,decltype(&std::free)> owner(path,std::free);
        mulib_fileserver_options_t file_options{0,nullptr,mime_type(path ? path : "")};
        result=mulib_fileserver_serve(&request,&file_options,mulib_fileserver_posix_load,&website.root,&response);
    } else result=mulib_webframework_dispatch(&website.router,&request,&response);
    if (result!=MULIB_HTTP_OK)
        result=reply(&response,result==MULIB_HTTP_INVALID ? 400 : 500,"Could not serve request\n");
    if (result==MULIB_HTTP_OK) send_response(fd,response,std::string_view(request.method)=="HEAD");
}

// The child owns the bound listener before the parent reports its PID.
bool detach(const char* path) {
    Fd log(open(path,O_WRONLY|O_CREAT|O_APPEND|O_CLOEXEC,0600));
    if (log.value<0) fail("open daemon log");
    Fd input(open("/dev/null",O_RDONLY|O_CLOEXEC));
    if (input.value<0) fail("open /dev/null");
    int channel[2];
    if (pipe(channel)<0) fail("daemon readiness pipe");
    Fd read_end(channel[0]),write_end(channel[1]);
    const pid_t pid=fork();
    if (pid<0) fail("fork daemon");
    if (pid>0) {
        write_end.close();
        char ready;
        ssize_t n;
        do { n=read(read_end.value,&ready,1); } while (n<0 && errno==EINTR);
        if (n!=1 || ready!='1') {
            waitpid(pid,nullptr,0);
            throw std::runtime_error("daemon failed to start");
        }
        std::cout << pid << '\n' << std::flush;
        return false;
    }
    read_end.close();
    if (setsid()<0 || dup2(input.value,STDIN_FILENO)<0 ||
        dup2(log.value,STDOUT_FILENO)<0 || dup2(log.value,STDERR_FILENO)<0) _exit(1);
    umask(027);
    if (write(write_end.value,"1",1)!=1) _exit(1);
    return true;
}

Value serve(ccamr::State&,Args args,ccamr::Span) {
    auto port=int_arg(args,1);
    if (port<1 || port>65535) throw std::runtime_error("invalid listen port");
    sockaddr_in address{};
    address.sin_family=AF_INET;
    address.sin_port=htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET,text_arg(args,0),&address.sin_addr)!=1)
        throw std::runtime_error("expected numeric IPv4 listen address");
    Fd root(*text_arg(args,2) ? open(text_arg(args,2),O_RDONLY|O_DIRECTORY|O_CLOEXEC) : -1);
    if (*text_arg(args,2) && root.value<0) fail("open static root");
    website.root=root.value;
    Fd listener(socket(AF_INET,SOCK_STREAM,0));
    if (listener.value<0) fail("socket");
    const int reuse=1;
    if (fcntl(listener.value,F_SETFD,FD_CLOEXEC)<0 || fcntl(listener.value,F_SETFL,O_NONBLOCK)<0 ||
        setsockopt(listener.value,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof(reuse))<0) fail("configure listener");
    if (bind(listener.value,reinterpret_cast<sockaddr*>(&address),sizeof(address))<0) fail("bind HTTP");
    if (listen(listener.value,64)<0) fail("listen HTTP");
    struct sigaction action{};
    action.sa_handler=stop;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGTERM,&action,nullptr)<0 || sigaction(SIGINT,&action,nullptr)<0) fail("install shutdown handler");
    if (website.log && !detach(website.log)) return {};
    std::set<pid_t> workers;
    while (!stopping) {
        for (auto it=workers.begin();it!=workers.end();) {
            const auto pid=waitpid(*it,nullptr,WNOHANG);
            if (pid>0 || (pid<0 && errno==ECHILD)) it=workers.erase(it);
            else ++it;
        }
        pollfd waiter{listener.value,POLLIN,0};
        const bool available=workers.size()<worker_limit;
        int ready=poll(available ? &waiter : nullptr,available ? 1 : 0,200);
        if (stopping) break;
        if (ready<0 && errno!=EINTR) { std::cerr << "HTTP poll: " << std::strerror(errno) << '\n'; break; }
        if (ready<=0 || !(waiter.revents&POLLIN)) continue;
        Fd client(accept(listener.value,nullptr,nullptr));
        if (client.value<0) continue;
        if (fcntl(client.value,F_SETFD,FD_CLOEXEC)<0) continue;
        const pid_t pid=fork();
        if (pid<0) { std::cerr << "HTTP worker fork: " << std::strerror(errno) << '\n'; continue; }
        if (pid==0) {
            listener.close();
            std::signal(SIGTERM,SIG_DFL);
            std::signal(SIGINT,SIG_DFL);
            std::signal(SIGPIPE,SIG_IGN);
            alarm(10);
            try { handle_client(client.value); }
            catch (const std::exception& e) { std::cerr << "HTTP worker: " << e.what() << '\n'; }
            _exit(0);
        }
        workers.insert(pid);
    }
    listener.close();
    for (auto pid:workers) kill(pid,SIGTERM);
    for (auto pid:workers) while (waitpid(pid,nullptr,0)<0 && errno==EINTR) {}
    return {};
}
}

void register_web(ccamr::State& state,const char* log_path) {
    website.log=log_path;
    state.register_function("tilly_http_route",add_route);
    state.register_function("tilly_http_serve",serve);
}
