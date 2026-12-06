#include "ccamr/ccamr.hpp"
#include "web.hpp"

#include "httplib.h"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <map>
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
constexpr size_t header_limit = 16384;
constexpr size_t body_limit = 1024 * 1024;
constexpr size_t file_limit = 16 * 1024 * 1024;
constexpr size_t worker_limit = 16;
struct Fd {
    int value;
    explicit Fd(int fd) : value(fd) {}
    Fd(const Fd&) = delete;
    ~Fd() { close(); }
    void close() { if (value >= 0) ::close(std::exchange(value,-1)); }
};
struct Response {
    int status;
    std::string type, body;
    size_t length;
    bool allow_static_methods = false;
    bool nosniff = false;
};
struct Route {
    ccamr::State& state;
    std::string type, body;
    Value handler;
    bool use_target;
    int status;
};
struct Website {
    std::map<std::pair<std::string,std::string>,Route> routes;
    int root = -1;
    const char* log = nullptr;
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

Response reply(int status,std::string_view text = {}) {
    return {status,"text/plain; charset=utf-8",std::string(text),text.size()};
}

Response route_reply(const Route& route,const httplib::Request& request) {
    try {
        if (route.handler.is_nil())
            return {route.status,route.type,route.body,route.body.size()};
        const Value input(route.use_target ? request.target : request.body);
        const auto result = ccamr::native_seams::call_value(route.state,route.handler,Args(&input,1),{});
        if (result.empty() || !result.front().as_string()) throw std::runtime_error("handler must return a string");
        const auto& body = *result.front().as_string();
        return {route.status,route.type,body,body.size()};
    } catch (const std::exception& e) {
        std::cerr << "Tilly HTTP handler: " << e.what() << '\n';
        return reply(500,"Internal Server Error\n");
    }
}

Value add_route(ccamr::State& state,Args args,ccamr::Span) {
    const std::string method = text_arg(args,0);
    const std::string path = text_arg(args,1);
    const std::string type = text_arg(args,2);
    auto status = int_arg(args,3);
    const auto body = string_arg(args,4);
    if (status < 100 || status > 599 || !httplib::detail::fields::is_field_value(type) ||
        (!body.empty() && (status < 200 || status == 204 || status == 304)))
        throw std::runtime_error("invalid route response metadata");
    if (!httplib::detail::fields::is_token(method) || !path.starts_with('/') ||
        path.find_first_of("?# \t\r\n") != path.npos || website.routes.size() >= 256 ||
        !website.routes.try_emplace({method,path},
            Route{state,type,std::string(body),args[5],string_arg(args,6)=="target",static_cast<int>(status)}).second)
        throw std::runtime_error("invalid, duplicate, or excessive HTTP route");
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

int read_request(httplib::Stream& stream,httplib::Request& request) {
    char buffer[2048];
    httplib::detail::stream_line_reader line(stream,buffer,sizeof(buffer));
    if (!line.getline()) return line.size() ? 400 : 0;
    if (line.size() > header_limit) return 413;
    if (!line.end_with_crlf()) return 400;
    std::string_view start(line.ptr(),line.size()-2);
    const auto method_end = start.find(' ');
    const auto target_end = start.rfind(' ');
    if (method_end == start.npos || method_end == target_end) return 400;
    request.method = start.substr(0,method_end);
    request.target = start.substr(method_end+1,target_end-method_end-1);
    request.version = start.substr(target_end+1);
    if (!httplib::detail::fields::is_token(request.method) ||
        (request.version != "HTTP/1.1" && request.version != "HTTP/1.0") ||
        !request.target.starts_with('/') ||
        request.target.find('#') != request.target.npos ||
        std::any_of(request.target.begin(),request.target.end(),[](unsigned char ch) {
            return ch <= ' ' || ch == 127;
        })) return 400;

    size_t size = line.size();
    for (size_t count = 0;; ++count) {
        if (!line.getline() || !line.end_with_crlf()) return 400;
        size += line.size();
        if (size > header_limit) return 413;
        if (line.size() == 2) break;
        if (count == 64) return 413;
        if (!httplib::detail::parse_header(line.ptr(),line.ptr()+line.size()-2,
            [&](const std::string& key,const std::string& value) {
                request.headers.emplace(key,value);
            })) return 400;
    }

    const auto hosts = request.get_header_value_count("Host");
    if (hosts > 1 || (request.version == "HTTP/1.1" &&
        (hosts == 0 || request.get_header_value("Host").empty()))) return 400;
    const auto lengths = request.get_header_value_count("Content-Length");
    const auto encodings = request.get_header_value_count("Transfer-Encoding");
    if (lengths > 1 || encodings > 1 || (lengths && encodings)) return 400;
    const auto receive = [&](const char* data,size_t n,size_t,size_t) {
        if (n > body_limit-request.body.size()) return false;
        request.body.append(data,n);
        return true;
    };
    if (encodings) {
        if (!httplib::detail::is_chunked_transfer_encoding(request.headers)) return 400;
        using Result = httplib::detail::ReadContentResult;
        bool too_large = false;
        const auto result = httplib::detail::read_content_chunked(stream,request,body_limit,
            [&](const char* data,size_t n,size_t offset,size_t total) {
                if (!receive(data,n,offset,total)) {
                    too_large = true;
                    return false;
                }
                return true;
            });
        if (too_large || result == Result::PayloadTooLarge) return 413;
        if (result != Result::Success) return 400;
    } else if (lengths) {
        const auto text = request.get_header_value("Content-Length");
        size_t length;
        const auto end = text.data()+text.size();
        const auto parsed = std::from_chars(text.data(),end,length);
        if (parsed.ec == std::errc::result_out_of_range) return 413;
        if (parsed.ec != std::errc{} || parsed.ptr != end) return 400;
        if (length > body_limit) return 413;
        if (!httplib::detail::read_content_with_length(stream,length,nullptr,receive)) return 400;
    }
    return 200;
}

Response static_response(const httplib::Request& request,std::string_view path) {
    const bool head = request.method == "HEAD";
    if (!head && request.method != "GET") {
        auto response = reply(405);
        response.allow_static_methods = true;
        return response;
    }
    path.remove_prefix(1);
    Fd directory(dup(website.root));
    if (directory.value < 0) return reply(500);
    for (;;) {
        const auto slash = path.find('/');
        const bool last = slash == path.npos;
        const auto encoded = path.substr(0,slash);
        if (!last && encoded.empty()) return reply(403);
        std::string part;
        for (size_t i=0;i<encoded.size();++i) {
            unsigned char ch = encoded[i];
            if (ch == '%') {
                if (encoded.size()-i < 3) return reply(403);
                unsigned value;
                const auto end = encoded.data()+i+3;
                const auto parsed = std::from_chars(encoded.data()+i+1,end,value,16);
                if (parsed.ec != std::errc{} || parsed.ptr != end) return reply(403);
                ch = static_cast<unsigned char>(value);
                i += 2;
            }
            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                  (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.'))
                return reply(403);
            part += static_cast<char>(ch);
        }
        if (part.starts_with('.')) return reply(403);
        if (part.empty()) part = "index.html";
        const int flags = O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC;
        Fd file(openat(directory.value,part.c_str(),flags|(last ? 0 : O_DIRECTORY)));
        if (file.value < 0) {
            if (errno == ENOENT) return reply(404);
            if (errno == ELOOP || errno == ENOTDIR || errno == EACCES) return reply(403);
            return reply(500);
        }
        if (!last) {
            directory.close();
            directory.value = std::exchange(file.value,-1);
            path.remove_prefix(slash+1);
            continue;
        }
        struct stat info{};
        if (fstat(file.value,&info) < 0) return reply(500);
        if (!S_ISREG(info.st_mode)) return reply(403);
        if (info.st_size < 0 || static_cast<uintmax_t>(info.st_size) > file_limit) return reply(413);
        Response response{200,mime_type(part),{},static_cast<size_t>(info.st_size)};
        response.nosniff = true;
        if (head) return response;
        char buffer[8192];
        for (;;) {
            const auto n = read(file.value,buffer,sizeof(buffer));
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) return reply(500);
            if (n == 0) break;
            if (static_cast<size_t>(n) > file_limit-response.body.size()) return reply(413);
            response.body.append(buffer,n);
        }
        response.length = response.body.size();
        return response;
    }
}

void send_data(int fd,std::string_view data) {
    while (!data.empty()) {
        const auto n=send(fd,data.data(),data.size(),0);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return;
        data.remove_prefix(static_cast<size_t>(n));
    }
}

void send_response(int fd,const Response& response,bool head) {
    std::string headers = "HTTP/1.1 " + std::to_string(response.status) + " " +
                          httplib::status_message(response.status) + "\r\nConnection: close\r\n";
    if (!response.type.empty()) headers += "Content-Type: " + response.type + "\r\n";
    if (response.allow_static_methods) headers += "Allow: GET, HEAD\r\n";
    if (response.nosniff) headers += "X-Content-Type-Options: nosniff\r\n";
    const bool allows_body = response.status >= 200 && response.status != 204 && response.status != 304;
    if (allows_body) headers += "Content-Length: " + std::to_string(response.length) + "\r\n";
    headers += "\r\n";
    send_data(fd,headers);
    if (!head && allows_body) send_data(fd,response.body);
}

void handle_client(int fd) {
    httplib::Request request;
    httplib::detail::SocketStream stream(fd,10,0,10,0);
    const int status = read_request(stream,request);
    if (!status) return;
    if (status != 200) {
        send_response(fd,reply(status,status == 413 ? "Request too large\n" : "Bad Request\n"),false);
        return;
    }
    const auto path = request.target.substr(0,request.target.find('?'));
    auto route = website.routes.find({request.method,path});
    const bool head = request.method == "HEAD";
    if (head && route == website.routes.end()) route = website.routes.find({"GET",path});
    if (route != website.routes.end()) send_response(fd,route_reply(route->second,request),head);
    else if (website.root >= 0) send_response(fd,static_response(request,path),head);
    else send_response(fd,reply(404,"Not Found\n"),head);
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
