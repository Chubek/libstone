#include <libevt/frooty.hpp>
#ifdef LIBEVT_HAS_EXTENS1BL
#include <libevt/frooty_extens1bl.hpp>
#endif
#include <charconv>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
namespace {
std::string read(const std::string& path,std::size_t max){
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error("cannot open "+path);
    std::string code;char c;
    while(in.get(c)){if(code.size()>=max)throw std::runtime_error("input too large");code.push_back(c);}
    if(!in.eof())throw std::runtime_error("read error");
    return code;
}
}
int main(int argc,char** argv)try{
 using namespace libevt::frooty;
 evt_backend backend=EVT_VIRTUAL;std::string source,proof_in,proof_out;
 Routes routes;bool routed=false;WorkerBindings bindings;
 for(int i=1;i<argc;++i){
  std::string opt=argv[i];
  if(opt=="--help"){std::cout<<"usage: frooty [--backend virtual|native|real] [--descriptor NAME FD] [--proof-out FILE | --proof-in FILE] [--route EMIT LANG FILE] SOURCE\n";return 0;}
  if(opt=="--descriptor"){
   if(i+2>=argc)throw std::runtime_error("--descriptor requires NAME FD");
   std::string name=argv[++i];std::string_view text=argv[++i];std::intptr_t descriptor=0;
   auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),descriptor);
   if(name.empty()||error!=std::errc{}||end!=text.data()+text.size()||
      !bindings.emplace(std::move(name),descriptor).second)
    throw std::runtime_error("invalid or duplicate descriptor binding");
  }else if(opt=="--route"){
#ifdef LIBEVT_HAS_EXTENS1BL
   if(i+3>=argc)throw std::runtime_error("--route requires EMIT LANG FILE");
   std::string emission=argv[++i],language=argv[++i],file=argv[++i];
   ScriptLanguage lang;
   if(language=="ccamr")lang=ScriptLanguage::ccamr;else if(language=="lazuli")lang=ScriptLanguage::lazuli;else if(language=="xtl")lang=ScriptLanguage::xtl;else throw std::runtime_error("unknown script language");
   routes.bind(emission,script_handler(lang,read(file,1048576),[](const Event& e,std::string_view message){std::cout<<"emit "<<e.payload<<": "<<message<<'\n';}));
   routed=true;
#else
   throw std::runtime_error("LibEvt without Extens1bl routes");
#endif
  }else if(opt=="--backend"||opt=="--proof-out"||opt=="--proof-in"){
   if(++i==argc)throw std::runtime_error("missing option value");
   std::string val=argv[i];
   if(opt=="--proof-out")proof_out=val;
   else if(opt=="--proof-in")proof_in=val;
   else if(val=="virtual")backend=EVT_VIRTUAL;else if(val=="native")backend=EVT_NATIVE;else if(val=="uv")backend=EVT_UV;
   else if(val=="real")backend=EVT_REAL;else throw std::runtime_error("unknown backend");
  }else if(source.empty()&&!opt.starts_with("-"))source=opt;else throw std::runtime_error("unexpected argument");
 }
 if(source.empty()||(!proof_in.empty()&&!proof_out.empty()))throw std::runtime_error("expected source; proof-in and proof-out are exclusive");
 auto ir=parse(read(source,65536));auto proof=proof_in.empty()?compile(ir):deserialize(read(proof_in,10*1024*1024));
 if(!verify(ir,proof))throw std::runtime_error("policy proof replay failed");
 if(routed)routes.validate(ir);
 if(!proof_out.empty()){
  auto bytes=serialize(proof);std::ofstream out(proof_out,std::ios::binary|std::ios::trunc);
  out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));out.close();if(!out)throw std::runtime_error("proof write failed");
 }
 std::cout<<"policy "<<rank_name(proof.rank)<<'\n';
 Handler handler;if(routed)handler=[&](const Event& event,uint64_t observed){routes.dispatch(event,observed);};
  for(auto& event:execute_with_workers(ir,proof,backend,bindings,handler)){
   std::cout<<event.time<<' ';
   if(event.worker.empty())std::cout<<event.timer<<' '<<event.payload;
   else std::cout<<"worker "<<event.worker<<' '<<event.payload<<' '<<event.status<<' '<<event.events;
   std::cout<<'\n';
  }
 return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
