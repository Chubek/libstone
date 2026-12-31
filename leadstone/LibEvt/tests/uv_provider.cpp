#include <libevt/uv.h>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <array>
#ifndef _WIN32
#include <unistd.h>
#include <csignal>
#endif
static unsigned assertions=0;
void must(bool b,const char* msg){++assertions;if(!b){std::cerr<<msg<<"\n";std::abort();}}
void uvok(int r,const char* msg){if(r<0)std::cerr<<msg<<": "<<uv_strerror(r)<<"\n";must(r==0,msg);}
void close_handle(void* h){uv_close(static_cast<uv_handle_t*>(h),nullptr);}
void alloc(uv_handle_t*,size_t n,uv_buf_t* buf){buf->base=static_cast<char*>(std::malloc(n));buf->len=buf->base?n:0;}
struct TCP {
    uv_tcp_t server{},client{},peer{};uv_connect_t connect{};uv_write_t write{};std::string read;bool sent=false;
    static constexpr char msg[]="hello libevt";
};
struct UDP {uv_udp_t server{},client{};uv_udp_send_t send{};bool received=false,sent=false;};
int main(int argc,char** argv){
    if(argc>1&&std::string(argv[1])=="--child")return 0;
    auto* l=evt_loop_new(EVT_UV);must(l!=nullptr,"uv loop create");
    auto* native=evt_uv_loop(l);must(native!=nullptr&&(evt_capabilities(l)&EVT_CAP_UV),"native uv access");
    int completed=0;evt_id id=0;
    uv_timer_t timer{};uvok(uv_timer_init(native,&timer),"uv timer init");
    timer.data=&completed;
    uvok(uv_timer_start(&timer,[](uv_timer_t* h){++*static_cast<int*>(h->data);close_handle(reinterpret_cast<uv_handle_t*>(h));},1,0),"uv timer start");
    uv_fs_t fs{};fs.data=&completed;
    uvok(uv_fs_stat(native,&fs,".",[](uv_fs_t* req){must(req->result>=0,"fs stat");++*static_cast<int*>(req->data);uv_fs_req_cleanup(req);}),"fs submit");
    uv_getaddrinfo_t dns{};dns.data=&completed;
    addrinfo hints{};hints.ai_family=AF_UNSPEC;hints.ai_socktype=SOCK_STREAM;
    uvok(uv_getaddrinfo(native,&dns,[](uv_getaddrinfo_t* req,int status,addrinfo* result){
        must(status==0&&result,"localhost DNS");uv_freeaddrinfo(result);++*static_cast<int*>(req->data);
    },"localhost",nullptr,&hints),"dns submit");
    uv_work_t work{};work.data=&completed;
    uvok(uv_queue_work(native,&work,[](uv_work_t*){},[](uv_work_t* w,int status){must(status==0,"uv worker");++*static_cast<int*>(w->data);}),"uv worker submit");
    uv_async_t async{};async.data=&completed;
    uvok(uv_async_init(native,&async,[](uv_async_t* h){++*static_cast<int*>(h->data);close_handle(reinterpret_cast<uv_handle_t*>(h));}),"native async");
    std::thread sender([&]{uvok(uv_async_send(&async),"native async send");});sender.join();
    // Portable process launch without a shell.
    std::array<char,4096> executable{};size_t exe_len=executable.size();
    uvok(uv_exepath(executable.data(),&exe_len),"exe path");
    char child_arg[]="--child";char* args[]={executable.data(),child_arg,nullptr};
    uv_process_t child{};child.data=&completed;
    uv_process_options_t proc{};proc.file=executable.data();proc.args=args;
    proc.exit_cb=[](uv_process_t* p,int64_t exit_status,int sig){must(exit_status==0&&sig==0,"child exit");++*static_cast<int*>(p->data);close_handle(reinterpret_cast<uv_handle_t*>(p));};
    uvok(uv_spawn(native,&child,&proc),"uv spawn");
    // Interleaving native callbacks with LibEvt scheduler and phases.
    must(evt_post(l,[](evt_loop*,evt_id,void* p){++*static_cast<int*>(p);},&completed,&id)==0,"posted callback");
    must(evt_phase_start(l,EVT_IDLE,[](evt_loop* p,evt_id id,int status,unsigned,void* data){
        must(status==0,"idle status");++*static_cast<int*>(data);must(evt_cancel(p,id)==0,"idle cancel");
    },&completed,&id)==0,"idle start");
#ifndef _WIN32
    int fds[2];must(pipe(fds)==0,"raw pipe");uv_pipe_t pipe_handle{};
    uvok(uv_pipe_init(native,&pipe_handle,0),"pipe init");uvok(uv_pipe_open(&pipe_handle,fds[0]),"pipe open");
    pipe_handle.data=&completed;
    uvok(uv_read_start(reinterpret_cast<uv_stream_t*>(&pipe_handle),alloc,[](uv_stream_t* stream,ssize_t n,const uv_buf_t* buf){
        must(n==1&&buf->base[0]=='z',"raw pipe read");std::free(buf->base);
        ++*static_cast<int*>(stream->data);close_handle(reinterpret_cast<uv_handle_t*>(stream));
    }),"pipe read start");
    must(write(fds[1],"z",1)==1,"write raw pipe");close(fds[1]);
    must(evt_signal_start(l,SIGUSR1,[](evt_loop* p,evt_id id,int s,unsigned sig,void* data){
        must(s==0&&sig==SIGUSR1,"signal");++*static_cast<int*>(data);must(evt_cancel(p,id)==0,"signal cancel");
    },&completed,&id)==0,"signal start");
    must(kill(getpid(),SIGUSR1)==0,"raise signal");
#endif
    // Raw IPv4 TCP listener/connect/stream write/read and UDP datagram.
    TCP tcp;
    uvok(uv_tcp_init(native,&tcp.server),"tcp server");
    uvok(uv_tcp_init(native,&tcp.client),"tcp client");
    tcp.server.data=tcp.client.data=&tcp;
    sockaddr_in bind{};uvok(uv_ip4_addr("127.0.0.1",0,&bind),"loopback address");
    int network=uv_tcp_bind(&tcp.server,reinterpret_cast<sockaddr*>(&bind),0);
    bool network_enabled=network==0;
    if(network==UV_EPERM||network==UV_EACCES){
        std::cout<<"loopback unavailable: "<<uv_strerror(network)<<"\n";
        close_handle(reinterpret_cast<uv_handle_t*>(&tcp.server));close_handle(reinterpret_cast<uv_handle_t*>(&tcp.client));
    }else{
        uvok(network,"tcp bind");uvok(uv_tcp_init(native,&tcp.peer),"tcp peer");tcp.peer.data=&tcp;
        uvok(uv_listen(reinterpret_cast<uv_stream_t*>(&tcp.server),16,[](uv_stream_t* server,int status){
            uvok(status,"tcp listen callback");auto& t=*static_cast<TCP*>(server->data);
            uvok(uv_accept(server,reinterpret_cast<uv_stream_t*>(&t.peer)),"accept");
            uvok(uv_read_start(reinterpret_cast<uv_stream_t*>(&t.peer),alloc,[](uv_stream_t* stream,ssize_t n,const uv_buf_t* buf){
                auto& t=*static_cast<TCP*>(stream->data);
                if(n>0)t.read.append(buf->base,static_cast<size_t>(n));
                std::free(buf->base);
                if(n==UV_EOF||t.read.size()>=sizeof(TCP::msg)-1){
                    must(t.read==TCP::msg,"tcp payload");close_handle(reinterpret_cast<uv_handle_t*>(&t.peer));
                    close_handle(reinterpret_cast<uv_handle_t*>(&t.server));
                }else must(n>=0,"tcp read");
            }),"tcp read start");
        }),"tcp listen");
        int size=sizeof bind;uvok(uv_tcp_getsockname(&tcp.server,reinterpret_cast<sockaddr*>(&bind),&size),"tcp sockname");
        tcp.connect.data=&tcp;
        uvok(uv_tcp_connect(&tcp.connect,&tcp.client,reinterpret_cast<sockaddr*>(&bind),[](uv_connect_t* conn,int r){
            uvok(r,"tcp connect");auto& t=*static_cast<TCP*>(conn->data);t.write.data=&t;
            auto buf=uv_buf_init(const_cast<char*>(TCP::msg),sizeof(TCP::msg)-1);
            uvok(uv_write(&t.write,reinterpret_cast<uv_stream_t*>(&t.client),&buf,1,[](uv_write_t* req,int s){
                uvok(s,"tcp write");auto& t=*static_cast<TCP*>(req->data);t.sent=true;close_handle(reinterpret_cast<uv_handle_t*>(&t.client));
            }),"tcp write submit");
        }),"tcp connect submit");
    }
    UDP udp;
    bool udp_enabled=false;
    if(network_enabled){
        uvok(uv_udp_init(native,&udp.server),"udp server");uvok(uv_udp_init(native,&udp.client),"udp client");
        udp.server.data=udp.client.data=udp.send.data=&udp;
        uvok(uv_ip4_addr("127.0.0.1",0,&bind),"udp addr");
        uvok(uv_udp_bind(&udp.server,reinterpret_cast<sockaddr*>(&bind),0),"udp bind");udp_enabled=true;
        int size=sizeof bind;uvok(uv_udp_getsockname(&udp.server,reinterpret_cast<sockaddr*>(&bind),&size),"udp sockname");
        uvok(uv_udp_recv_start(&udp.server,alloc,[](uv_udp_t* h,ssize_t n,const uv_buf_t* buf,const sockaddr* addr,unsigned){
            auto& u=*static_cast<UDP*>(h->data);if(addr){must(n==3&&std::memcmp(buf->base,"udp",3)==0,"UDP payload");u.received=true;close_handle(reinterpret_cast<uv_handle_t*>(h));}
            std::free(buf->base);
        }),"udp receive");
        // Keep message storage alive through async send.
        static char payload[]="udp";auto buf=uv_buf_init(payload,3);
        uvok(uv_udp_send(&udp.send,&udp.client,&buf,1,reinterpret_cast<sockaddr*>(&bind),[](uv_udp_send_t* req,int s){
            uvok(s,"udp send");auto& u=*static_cast<UDP*>(req->data);u.sent=true;close_handle(reinterpret_cast<uv_handle_t*>(&u.client));
        }),"udp send submit");
    }
    must(evt_loop_free(l)==EVT_EBUSY,"foreign handles/requests block free");
    must(evt_run(l,EVT_RUN_DEFAULT)==0,"combined event loop");
#ifndef _WIN32
    must(completed==10,"native timer/file/DNS/work/async/process/pipe/signal/phase/post");
#else
    must(completed==8,"native timer/file/DNS/work/async/process/phase/post");
#endif
    if(network_enabled)must(tcp.sent&&tcp.read==TCP::msg,"TCP completed");
    if(udp_enabled)must(udp.sent&&udp.received,"UDP completed");
    uv_cpu_info_t* cpus=nullptr;int ncpu=0;uvok(uv_cpu_info(&cpus,&ncpu),"native system query");must(ncpu>0,"CPU count");uv_free_cpu_info(cpus,ncpu);
    must(evt_loop_free(l)==0,"free native loop");
    std::cout<<assertions<<" native libuv provider checks, loopback "<<(network_enabled?"tested":"not available")<<"\n";
}
