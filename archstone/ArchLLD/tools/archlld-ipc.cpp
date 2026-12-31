#include <archlld/ipc.h>
#include <charconv>
#include <cstdint>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>
namespace {
template<class T> T integer(std::string_view text){
    T n=0;const auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),n);
    if(error!=std::errc{}||end!=text.data()+text.size())throw std::runtime_error("invalid numeric option");
    return n;
}
void usage(){
    std::cerr<<"usage: archlld-ipc serve --formats DIRECTORY --read-fd N --write-fd N"
             <<" [--timeout-ms N] [--max-frame N] [--max-inputs N] [--max-requests N] [--deny-link] [--session-store DIRECTORY]\n"
             <<"Only explicit inherited local pipe descriptors are accepted. No listener is created.\n";
}
}
int main(int argc,char** argv){
    try{
        if(argc==2&&std::string_view(argv[1])=="--version"){
            std::cout<<"ArchLLD IPC protocol 1 ("<<(archlld_ipc_available()?"IPCtk":"unavailable")<<")\n";return 0;
        }
        if(argc<2||std::string_view(argv[1])!="serve"){usage();return 2;}
        if(!archlld_ipc_available())throw std::runtime_error("IPCtk transport unavailable in build");
        auto limits=archlld_ipc_default_limits();
        const char* formats=nullptr;const char* session_dir=nullptr;int read_fd=-1,write_fd=-1;
        for(int i=2;i<argc;++i){
            const auto arg=std::string_view(argv[i]);
            if(arg=="--deny-link"){limits.allow_link=0;continue;}
            if(i+1==argc)throw std::runtime_error("missing option value");
            const char* value=argv[++i];
            if(arg=="--formats")formats=value;
            else if(arg=="--session-store")session_dir=value;
            else if(arg=="--read-fd")read_fd=integer<int>(value);
            else if(arg=="--write-fd")write_fd=integer<int>(value);
            else if(arg=="--timeout-ms")limits.timeout_ms=integer<uint32_t>(value);
            else if(arg=="--max-frame")limits.max_frame=integer<size_t>(value);
            else if(arg=="--max-inputs")limits.max_inputs=integer<size_t>(value);
            else if(arg=="--max-requests")limits.max_requests=integer<size_t>(value);
            else throw std::runtime_error("unknown IPC service option");
        }
        if(!formats||!*formats||read_fd<0||write_fd<0||read_fd==write_fd)throw std::runtime_error("missing/invalid explicit service configuration");
        std::unique_ptr<archlld_ipc_channel,decltype(&archlld_ipc_close)> channel(archlld_ipc_adopt(read_fd,write_fd,&limits),archlld_ipc_close);
        if(!channel)throw std::runtime_error("cannot adopt IPC endpoint");
        std::unique_ptr<archlld_context,decltype(&archlld_close)> ctx(archlld_open(formats),archlld_close);
        if(!ctx)throw std::runtime_error("cannot open configured ArchBFO catalogue");
        archlld_session* raw=nullptr;
        if(session_dir&&archlld_session_open(ctx.get(),session_dir,&raw))throw std::runtime_error(archlld_error(ctx.get()));
        std::unique_ptr<archlld_session,decltype(&archlld_session_close)> session(raw,archlld_session_close);
        if(archlld_ipc_serve_session(channel.get(),ctx.get(),session.get()))throw std::runtime_error(archlld_ipc_error(channel.get()));
        return 0;
    }catch(const std::exception& e){std::cerr<<"archlld-ipc: "<<e.what()<<'\n';return 1;}
}
