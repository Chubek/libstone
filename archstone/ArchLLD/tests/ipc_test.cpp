#include <archlld/ipc.hpp>
#include <archlld/ipc.h>
#include <chrono>
#include <cstring>
#include <iostream>
#include <filesystem>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <thread>
#include <string>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/wait.h>
#include <unistd.h>
#endif
using namespace archlld::ipc;
namespace {
int checks=0;
void check(bool value,const char* description){if(!value)throw std::runtime_error(description);++checks;}
template<class F> void rejects(F f,const char* description){try{f();}catch(const std::exception&){++checks;return;}throw std::runtime_error(description);}
void put(Bytes& b,std::size_t off,std::uint64_t n,unsigned size){for(unsigned i=0;i<size;++i){b.at(off+i)=static_cast<std::uint8_t>(n);n>>=8;}}
void copy(Bytes& b,std::size_t at,const char* data,std::size_t count){std::memcpy(b.data()+at,data,count);}
Bytes object(){
    // Host-independent, bounded ELF64 AMD64 relocatable with .text, a
    // global _start, symbol and string tables. Never execute this fixture.
    Bytes b(160+5*64);
    b[0]=0x7f;b[1]='E';b[2]='L';b[3]='F';b[4]=2;b[5]=1;b[6]=1;
    put(b,16,1,2);put(b,18,62,2);put(b,20,1,4);put(b,40,160,8);
    put(b,52,64,2);put(b,58,64,2);put(b,60,5,2);put(b,62,4,2);
    b[64]=0xc3; // return instruction, not invoked by service
    put(b,72+24,1,4);b[72+24+4]=0x12;put(b,72+24+6,1,2);put(b,72+24+16,1,8);
    const char strtab[]="\0_start";copy(b,120,strtab,sizeof(strtab));
    const char shstrtab[]="\0.text\0.symtab\0.strtab\0.shstrtab";copy(b,128,shstrtab,sizeof(shstrtab));
    auto section=[&](unsigned index,unsigned name,unsigned type,std::uint64_t flags,unsigned offset,unsigned size,unsigned align,unsigned entsize,unsigned link,unsigned info){
        const auto at=160+64*index;put(b,at,name,4);put(b,at+4,type,4);put(b,at+8,flags,8);
        put(b,at+24,offset,8);put(b,at+32,size,8);put(b,at+40,link,4);put(b,at+44,info,4);put(b,at+48,align,8);put(b,at+56,entsize,8);
    };
    section(1,1,1,6,64,1,16,0,0,0);
    section(2,7,2,0,72,48,8,24,3,1);
    section(3,15,3,0,120,sizeof(strtab),1,0,0,0);
    section(4,23,3,0,128,sizeof(shstrtab),1,0,0,0);
    return b;
}
#if defined(__unix__) || defined(__APPLE__)
void wait_child(pid_t pid){
    int status=0;check(::waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"IPC child failed");
}
uint64_t revision(const std::string& report){
    const std::string marker="\"revision\":";auto at=report.find(marker);if(at==std::string::npos)throw std::runtime_error("missing remote revision");
    return std::stoull(report.substr(at+marker.size()));
}
void raw_write(int fd,const Bytes& data){
    check(::write(fd,data.data(),data.size())==static_cast<ssize_t>(data.size()),"raw test write");
}
#endif
}
int main(int argc,char** argv){
    try{
        check(argc==2,"pass ArchBFO catalogue directory");
        if(!available()){
            check(!archlld_ipc_available(),"C and C++ IPC availability differ");
            rejects([]{(void)make_pair();},"disabled IPC must reject");
            std::cout<<checks<<" disabled IPC checks\n";return 0;
        }
#if defined(__unix__) || defined(__APPLE__)
        check(archlld_ipc_available(),"IPC C API enabled");
        auto fixture=object();
        {
            auto pair=make_pair();
            const auto pid=fork();check(pid>=0,"fork failed");
            if(pid==0){
                pair.client.close();
                try{
                    std::unique_ptr<archlld_context,decltype(&archlld_close)> ctx(archlld_open(argv[1]),archlld_close);
                    if(!ctx)_exit(2);
                    Service service(pair.server,ctx.get());service.run();_exit(0);
                }catch(const std::exception& e){std::cerr<<"IPC child: "<<e.what()<<'\n';_exit(3);}
            }
            pair.server.close();Client client(pair.client);
            auto ping=client.call({});check(ping.id==1&&ping.status==Status::ok&&ping.report.find("IPCtk pipes")!=std::string::npos,"remote ping");
            Request req;req.operation=Operation::inspect;req.inputs.push_back({"fixture.o",fixture});req.format="elf64le";
            auto inspected=client.call(req);check(inspected.id==2&&inspected.status==Status::ok&&inspected.report.find("elf64le")!=std::string::npos,"remote inspect");
            check(!inspected.gbin.empty(),"remote graph");
            req.operation=Operation::link;req.format.clear();
            auto linked=client.call(req);
            if(linked.status!=Status::ok)throw std::runtime_error("remote link: "+linked.error);
            check(linked.id==3&&!linked.image.empty()&&!linked.proofs.empty(),"remote proof-carrying link");
            req.operation=Operation::verify;req.inputs[0]={"image",linked.image};req.proof=linked.proofs;
            auto checked=client.call(req);check(checked.id==4&&checked.status==Status::ok,"remote proof verification");
            req.proof="not a proof";auto bad=client.call(req);
            check(bad.id==5&&bad.status==Status::failed&&!bad.error.empty(),"recoverable verification error");
            req.operation=Operation::virtual_load;req.proof.clear();req.base=0;
            auto loaded=client.call(req);
            check(loaded.id==6&&loaded.status==Status::ok&&loaded.report.find("\"initialized\":false")!=std::string::npos,"remote virtual load without execution");
            req.operation=Operation::inspect;req.inputs[0]={"never read /etc/passwd",{}};
            auto missing=client.call(req);check(missing.id==7&&missing.status==Status::failed,"logical file name does not authorize file reads");
            check(client.call({}).id==8,"recoverable error preserves protocol state");
            req=Request{};req.operation=Operation::session_history;req.session_name="main";
            check(client.call(req).status==Status::denied,"session store disabled by default");
            req.session_name="../passwd";rejects([&]{(void)client.call(req);},"logical session names may not contain paths");
            pair.client.close();wait_child(pid);
        }
        {
            auto limits=archlld_ipc_default_limits();limits.allow_link=0;limits.max_requests=3;
            archlld_ipc_channel *client=nullptr,*server=nullptr;
            check(!archlld_ipc_pair(&limits,&client,&server),"C IPC endpoints");
            const auto pid=fork();check(pid>=0,"fork failed");
            if(pid==0){
                archlld_ipc_close(client);
                auto ctx=archlld_open(argv[1]);if(!ctx)_exit(2);
                const auto code=archlld_ipc_serve(server,ctx);archlld_ipc_close(server);archlld_close(ctx);_exit(code?3:0);
            }
            archlld_ipc_close(server);
            // Exercise the documented explicit inherited-duplex API. Dup the
            // two capability descriptors before destroying original endpoint.
            const int r=dup(archlld_ipc_read_fd(client)),w=dup(archlld_ipc_write_fd(client));
            archlld_ipc_close(client);client=archlld_ipc_adopt(r,w,&limits);check(client!=nullptr,"C IPC descriptor adoption");
            archlld_result* output=nullptr;
            const archlld_input in{"in.o",fixture.data(),fixture.size()};
            check(!archlld_ipc_request(client,ARCHLLD_IPC_INSPECT,&in,1,nullptr,"elf64le",nullptr,&output)&&output,"C remote inspect");
            check(std::strstr(archlld_result_report(output),"elf64le")!=nullptr,"C remote report");archlld_result_free(output);output=nullptr;
            check(archlld_ipc_request(client,ARCHLLD_IPC_LINK,&in,1,nullptr,nullptr,nullptr,&output)!=0&&!output,"service link policy denied");
            check(std::strstr(archlld_ipc_error(client),"disabled")!=nullptr,"C denied diagnostics");
            check(!archlld_ipc_request(client,ARCHLLD_IPC_PING,nullptr,0,nullptr,nullptr,nullptr,&output)&&output,"C ping after refusal");
            archlld_result_free(output);output=nullptr;
            check(archlld_ipc_request(client,ARCHLLD_IPC_PING,nullptr,0,nullptr,nullptr,nullptr,&output)!=0&&!output,"C request quota");
            archlld_ipc_close(client);wait_child(pid);
        }
        {
            char temp[]="/tmp/archlld-ipc-store-XXXXXX";
            auto* made=mkdtemp(temp);check(made!=nullptr,"temporary owner session store");
            struct Cleanup{std::filesystem::path path;~Cleanup(){std::filesystem::remove_all(path);}} cleanup{made};
            auto pair=make_pair();const auto pid=fork();check(pid>=0,"fork failed");
            if(pid==0){
                pair.client.close();
                try{
                    std::unique_ptr<archlld_context,decltype(&archlld_close)> ctx(archlld_open(argv[1]),archlld_close);
                    if(!ctx)_exit(2);
                    archlld_session* raw=nullptr;if(archlld_session_open(ctx.get(),made,&raw))_exit(3);
                    std::unique_ptr<archlld_session,decltype(&archlld_session_close)> session(raw,archlld_session_close);
                    Service service(pair.server,ctx.get(),session.get());service.run();_exit(0);
                }catch(const std::exception& e){std::cerr<<"IPC session child: "<<e.what()<<'\n';_exit(4);}
            }
            pair.server.close();Client client(pair.client);
            Request req;req.operation=Operation::session_link;req.session_name="main";req.inputs.push_back({"fixture.o",fixture});
            auto first=client.call(req);
            if(first.status!=Status::ok)throw std::runtime_error("remote session link: "+first.error);
            check(first.report.find("\"cache_hit\":false")!=std::string::npos,"remote session initial miss");
            const auto one=revision(first.report);auto again=client.call(req);
            check(again.status==Status::ok&&again.report.find("\"cache_hit\":true")!=std::string::npos&&revision(again.report)==one&&again.image==first.image,"remote durable exact cache hit");
            req.base=0x500000;auto next=client.call(req);
            check(next.status==Status::ok&&next.report.find("\"cache_hit\":false")!=std::string::npos&&next.image!=first.image,"remote session policy invalidation");
            const auto two=revision(next.report);check(two>one,"remote monotonic revision");
            Request history;history.operation=Operation::session_history;history.session_name="main";
            auto trace=client.call(history);check(trace.status==Status::ok&&trace.report.find(std::to_string(one))!=std::string::npos&&trace.report.find(std::to_string(two))!=std::string::npos,"remote history");
            Request diff;diff.operation=Operation::session_compare;diff.revision=one;diff.other_revision=two;
            auto compared=client.call(diff);check(compared.status==Status::ok&&compared.report.find("policy")!=std::string::npos,"remote comparison");
            Request forked;forked.operation=Operation::session_fork;forked.session_name="alternate";forked.revision=one;
            check(client.call(forked).status==Status::ok,"remote fork");
            req.base=0x400000;req.session_name="alternate";auto branch=client.call(req);
            check(branch.status==Status::ok&&branch.image==first.image&&branch.report.find("\"cache_hit\":true")!=std::string::npos,"remote fork preserves artifact");
            Request restore;restore.operation=Operation::session_restore;restore.session_name="main";restore.expected_revision=one;restore.revision=one;
            check(client.call(restore).status==Status::failed,"remote stale optimistic restore rejected");
            restore.expected_revision=two;check(client.call(restore).status==Status::ok,"remote restore");
            req.session_name="main";auto recovered=client.call(req);
            check(recovered.status==Status::ok&&recovered.image==first.image&&recovered.report.find("\"cache_hit\":true")!=std::string::npos,"remote restored artifact");
            pair.client.close();wait_child(pid);
        }
        {
            auto pair=make_pair();pair.server.close();Client client(pair.client);
            rejects([&]{(void)client.call({});},"closed peer not detected");
            check(!pair.client.is_open(),"closed peer poisons endpoint without SIGPIPE death");
        }
        {
            Limits l;l.timeout=std::chrono::milliseconds(25);auto pair=make_pair(l);Client client(pair.client);
            const auto start=std::chrono::steady_clock::now();
            rejects([&]{(void)client.call({});},"nonresponsive peer should time out");
            check(std::chrono::steady_clock::now()-start<std::chrono::seconds(2)&&!pair.client.is_open(),"bounded deadline");
        }
        {
            Limits l;l.max_frame=128;auto pair=make_pair(l);Client client(pair.client);
            auto big=fixture;big.resize(256);Request req;req.operation=Operation::inspect;req.inputs.push_back({"big",big});
            rejects([&]{(void)client.call(req);},"request budget not enforced");
            check(pair.client.is_open(),"local oversized request leaves channel usable");
            std::stop_source stop;stop.request_stop();
            rejects([&]{(void)client.call({},stop.get_token());},"cancelled I/O should fail");
            check(!pair.client.is_open(),"cancelled exchange closes channel");
        }
        {
            // Validate header independently of body parsing (no oversized
            // allocation and no protocol resynchronization after corruption).
            auto pair=make_pair();Bytes header(28);copy(header,0,"ALLD",4);
            put(header,4,2,2);put(header,6,1,2);put(header,12,1,8);raw_write(pair.client.write_fd(),header);
            Service service(pair.server,nullptr);
            rejects([&]{(void)service.serve_one();},"wrong protocol version accepted");
            check(!pair.server.is_open(),"bad header closes endpoint");
        }
        {
            auto pair=make_pair();Bytes header(28);copy(header,0,"ALLD",4);
            put(header,4,1,2);put(header,6,1,2);put(header,12,1,8);put(header,24,UINT32_MAX,4);raw_write(pair.client.write_fd(),header);
            Service service(pair.server,nullptr);rejects([&]{(void)service.serve_one();},"over-budget peer header accepted");
            check(!pair.server.is_open(),"over-budget peer closes endpoint");
        }
        {
            auto pair=make_pair();Bytes header(28);copy(header,0,"ALLD",4);
            put(header,4,1,2);put(header,6,1,2);put(header,12,1,8);put(header,24,8,4);raw_write(pair.client.write_fd(),header);
            pair.client.close();Service service(pair.server,nullptr);rejects([&]{(void)service.serve_one();},"truncated payload accepted");
            check(!pair.server.is_open(),"truncated frame closes endpoint");
        }
        {
            // Complete but malformed request: server writes a correlated
            // application failure, then rejects a repeated request ID.
            auto pair=make_pair();Bytes header(28);copy(header,0,"ALLD",4);
            put(header,4,1,2);put(header,6,1,2);put(header,12,1,8);raw_write(pair.client.write_fd(),header);
            Service service(pair.server,nullptr);check(service.serve_one(),"malformed body must produce a recoverable response");
            Bytes reply(256);auto count=::read(pair.client.read_fd(),reply.data(),reply.size());
            check(count>=28&&reply[6]==2&&reply[20]==2&&reply[12]==1,"malformed response ID/status");
            raw_write(pair.client.write_fd(),header);rejects([&]{(void)service.serve_one();},"replayed ID accepted");
            check(!pair.server.is_open(),"replayed ID closes endpoint");
        }
        {
            auto pair=make_pair();Service service(pair.server,nullptr);std::stop_source stop;
            std::jthread trigger([&]{std::this_thread::sleep_for(std::chrono::milliseconds(20));stop.request_stop();});
            const auto start=std::chrono::steady_clock::now();
            check(!service.serve_one(stop.get_token())&&!pair.server.is_open(),"server blocked I/O cancellation");
            check(std::chrono::steady_clock::now()-start<std::chrono::seconds(2),"server cancellation latency");
        }
#else
        throw std::runtime_error("IPC unexpectedly enabled on unsupported platform");
#endif
        std::cout<<checks<<" IPC checks passed\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
