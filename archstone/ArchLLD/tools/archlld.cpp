#include <archlld/archlld.h>
#include <archlld/embedding.h>
#include <archlld/rewrite.hpp>
#include <archbfo/core.hpp>
#include <iostream>
#include <memory>
#include <cstdlib>
#include <charconv>
#include <filesystem>
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#ifdef __unix__
#include <sys/stat.h>
#endif
namespace {
using Bytes=archbfo::Bytes;
using Result=std::unique_ptr<archlld_result,decltype(&archlld_result_free)>;
std::uint64_t number(std::string_view s){uint64_t n=0;int b=10;if(s.starts_with("0x")){b=16;s.remove_prefix(2);}auto[p,e]=std::from_chars(s.data(),s.data()+s.size(),n,b);if(e!=std::errc{}||p!=s.data()+s.size())throw std::runtime_error("invalid integer");return n;}
void check(int code,archlld_context* c){if(code)throw std::runtime_error(archlld_error(c));}
void save(std::string_view filename,const uint8_t* b,size_t n){
    if(filename.empty())return;
#ifdef _WIN32
    auto dst=std::filesystem::path(std::string(filename));std::filesystem::path tmp;
    HANDLE h=INVALID_HANDLE_VALUE;
    for(unsigned attempt=0;attempt<128;++attempt){tmp=dst;tmp+=L".archlld."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L"."+std::to_wstring(attempt);
        h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);if(h!=INVALID_HANDLE_VALUE)break;
        if(GetLastError()!=ERROR_FILE_EXISTS)throw std::runtime_error("cannot create temporary output");}
    if(h==INVALID_HANDLE_VALUE)throw std::runtime_error("temporary output collision");
    try{size_t pos=0;while(pos<n){DWORD count=0;if(!WriteFile(h,b+pos,DWORD(std::min<size_t>(n-pos,1u<<20)),&count,nullptr)||!count)throw std::runtime_error("output write failed");pos+=count;}
        if(!FlushFileBuffers(h))throw std::runtime_error("output flush failed");CloseHandle(h);h=INVALID_HANDLE_VALUE;
        if(!MoveFileExW(tmp.c_str(),dst.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("output publication failed");
    }catch(...){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);DeleteFileW(tmp.c_str());throw;}
#else
    archbfo::save_file(std::string(filename),std::span<const uint8_t>(b,n));
#endif
}
void save_text(std::string_view filename,std::string_view text){save(filename,reinterpret_cast<const uint8_t*>(text.data()),text.size());}
void help(){
    std::cout<<"archlld [--formats DIRECTORY] COMMAND\n"
    "  inspect FILE [--format F] [--dot FILE] [--gbin FILE]\n"
    "  debug FILE | source FILE ADDRESS\n"
    "  virtual-load FILE [--format F] [--base ADDRESS]\n"
    "  link -o IMAGE [--entry SYMBOL] [--base ADDRESS] [--structural] [--gc] [--strip-debug] [-r] [--proof FILE] [--dot FILE] [--gbin FILE] [--script LANGUAGE FILE] INPUT...\n"
    "  native-link --mode partial|shared|pie -o IMAGE --structural [--needed NAME] INPUT...\n"
    "  session-link DATABASE SESSION [link arguments]\n"
    "  history DATABASE SESSION | fork DATABASE NEW_SESSION REV | restore DATABASE SESSION EXPECTED REV\n"
    "  verify IMAGE PROOF | rewrite EXPRESSION RULESFILE\n";
}
}
int main(int argc,char** argv){
    try{
        std::vector<std::string> a(argv+1,argv+argc);
        if(a.empty()||a[0]=="--help"||a[0]=="-h"){help();return 0;}
        auto formatdir=std::getenv("ARCHBFO_FORMAT_PATH")?std::string(std::getenv("ARCHBFO_FORMAT_PATH")):std::string(ARCHLLD_FORMAT_DIR);
        if(a.size()>=2&&a[0]=="--formats"){formatdir=a[1];a.erase(a.begin(),a.begin()+2);}
        if(a.empty())throw std::runtime_error("missing command");auto command=a[0];a.erase(a.begin());
        if(command=="rewrite"){
            if(a.size()!=2)throw std::runtime_error("rewrite needs expression and rules file");
            auto rules=archbfo::as_text(archbfo::load_file(a[1],1<<20));auto r=archlld::rewrite_expression(a[0],rules);
            std::cout<<r.expression<<"\n";for(auto& p:r.certificates)std::cout<<p<<"\n";return 0;
        }
        std::unique_ptr<archlld_context,decltype(&archlld_close)> c(archlld_open(formatdir.c_str()),archlld_close);
        if(!c)throw std::runtime_error("cannot load ArchBFO format catalogue; set ARCHBFO_FORMAT_PATH");
        archlld_result* raw=nullptr;std::unique_ptr<archlld_session,decltype(&archlld_session_close)> sess(nullptr,archlld_session_close);
        std::string session;
        if(command=="session-link"||command=="history"||command=="fork"||command=="restore"){
            if(a.size()<2)throw std::runtime_error("missing session directory/name");archlld_session* s=nullptr;
            check(archlld_session_open(c.get(),a[0].c_str(),&s),c.get());sess.reset(s);session=a[1];a.erase(a.begin(),a.begin()+2);
        }
        if(command=="history"){if(!a.empty())throw std::runtime_error("unexpected argument");check(archlld_session_history(c.get(),sess.get(),session.c_str(),&raw),c.get());}
        else if(command=="fork"){if(a.size()!=1)throw std::runtime_error("missing revision");check(archlld_session_fork(c.get(),sess.get(),session.c_str(),number(a[0])),c.get());return 0;}
        else if(command=="restore"){if(a.size()!=2)throw std::runtime_error("restore expects current and source revisions");check(archlld_session_restore(c.get(),sess.get(),session.c_str(),number(a[0]),number(a[1])),c.get());return 0;}
        else if(command=="debug"||command=="source"){
            if(a.size()!=(command=="debug"?1u:2u))throw std::runtime_error("debug expects a file; source expects file/address");
            auto data=archbfo::load_file(a[0]);archlld_input in{a[0].c_str(),data.data(),data.size()};
            check(command=="debug"?archlld_debug_report(c.get(),&in,&raw):archlld_debug_source(c.get(),&in,number(a[1]),&raw),c.get());
        }
        else if(command=="verify"){
            if(a.size()!=2)throw std::runtime_error("verify expects image and proof");
            auto b=archbfo::load_file(a[0]);auto proof=archbfo::as_text(archbfo::load_file(a[1],128u<<20));
            archlld_input in{a[0].c_str(),b.data(),b.size()};check(archlld_verify(c.get(),&in,proof.c_str()),c.get());std::cout<<"local LLX certificates verified\n";return 0;
        }
        else{
            auto opts=archlld_default_options();std::string output,format,entry,dot,gbin,proof,lang,script;uint64_t requested=0;std::vector<std::string> paths,needed;int native_mode=-1;bool strip_debug=false;
            for(size_t i=0;i<a.size();++i){auto x=a[i];auto arg=[&]{if(++i>=a.size())throw std::runtime_error("missing value for "+x);return a[i];};
                if(x=="-o")output=arg();else if(x=="--mode"){auto mode=arg();native_mode=mode=="partial"?0:mode=="shared"?1:mode=="pie"?2:-1;if(native_mode<0)throw std::runtime_error("unknown native mode");}else if(x=="--needed")needed.push_back(arg());else if(x=="--format")format=arg();else if(x=="--entry")entry=arg();else if(x=="--base")opts.base=requested=number(arg());
                else if(x=="--dot")dot=arg();else if(x=="--gbin")gbin=arg();else if(x=="--proof")proof=arg();else if(x=="--structural")opts.proof_required=0;else if(x=="--gc")opts.collect=1;else if(x=="--strip-debug")strip_debug=true;else if(x=="-r")opts.relocatable=1;
                else if(x=="--script"){lang=arg();script=archbfo::as_text(archbfo::load_file(arg(),1<<20));}
                else if(x=="--"){while(++i<a.size())paths.push_back(a[i]);break;}
                else if(x.starts_with("-"))throw std::runtime_error("unknown option "+x);else paths.push_back(x);
            }
            if(!entry.empty())opts.entry=entry.c_str();
            std::vector<Bytes> contents;std::vector<archlld_input> in;for(auto& path:paths)contents.push_back(archbfo::load_file(path));
            for(size_t i=0;i<paths.size();++i)in.push_back({paths[i].c_str(),contents[i].data(),contents[i].size()});
            if(command=="inspect"||command=="virtual-load"){
                if(in.size()!=1||!output.empty()||!lang.empty())throw std::runtime_error("expected one file");
                check(command=="inspect"?archlld_inspect(c.get(),in.data(),format.c_str(),&raw):archlld_virtual_load(c.get(),in.data(),format.c_str(),requested,&raw),c.get());
            }else if(command=="native-link"){
                if(output.empty()||native_mode<0||opts.proof_required||!lang.empty()||!format.empty()||opts.collect||!proof.empty())throw std::runtime_error("native-link requires explicit --mode, -o and --structural");
                std::vector<const char*> libs;for(auto& item:needed)libs.push_back(item.c_str());
                check(archlld_native_link(c.get(),in.data(),in.size(),native_mode,opts.entry,libs.data(),libs.size(),&raw),c.get());
                opts.relocatable=native_mode!=2;
            }else if(command=="link"||command=="session-link"){
                if(native_mode>=0||!needed.empty())throw std::runtime_error("native mode requires native-link");
                if(output.empty())throw std::runtime_error("link requires -o");if(!format.empty())throw std::runtime_error("link does not accept a forced format");
                if(command=="session-link"){if(!lang.empty())throw std::runtime_error("session policy scripts require a separately fingerprinted native extension");auto config=archlld_default_link_config();config.core=opts;config.preserve_debug=!strip_debug;check(archlld_session_link_ex(c.get(),sess.get(),session.c_str(),in.data(),in.size(),&config,&raw),c.get());}
                else if(!lang.empty()){if(strip_debug)throw std::runtime_error("strip-debug is not supported with script mode");check(archlld_policy_link(c.get(),in.data(),in.size(),&opts,lang.c_str(),script.c_str(),&raw),c.get());}
                else {auto config=archlld_default_link_config();config.core=opts;config.preserve_debug=!strip_debug;check(archlld_link_ex(c.get(),in.data(),in.size(),&config,&raw),c.get());}
            }else throw std::runtime_error("unknown command "+command);
            Result r(raw,archlld_result_free);raw=nullptr;size_t n=0;
            auto p=archlld_result_bytes(r.get(),&n);
            if(!output.empty()){save(output,p,n);
#ifdef __unix__
                if(!opts.relocatable&&chmod(output.c_str(),0755))throw std::runtime_error("chmod failed");
#endif
            }
            if(!proof.empty())save_text(proof,archlld_result_proofs(r.get()));
            if(!dot.empty())save_text(dot,archlld_result_dot(r.get()));
            p=archlld_result_gbin(r.get(),&n);if(!gbin.empty())save(gbin,p,n);
            std::cout<<archlld_result_report(r.get())<<"\n";return 0;
        }
        Result r(raw,archlld_result_free);std::cout<<archlld_result_report(r.get())<<"\n";return 0;
    }catch(const std::exception& e){std::cerr<<"archlld: "<<e.what()<<"\n";return 1;}
}
