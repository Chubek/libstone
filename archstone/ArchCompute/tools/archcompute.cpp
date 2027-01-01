#include <archcompute/compute.hpp>
#include <charconv>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
using namespace archcompute;
namespace {
std::string file(const char* path){
    std::ifstream in(path,std::ios::binary);if(!in)throw std::runtime_error("cannot open input");
    std::string s;char c;while(in.get(c)){if(s.size()>=1u<<20)throw std::runtime_error("input size limit");s+=c;}return s;
}
int integer(const char* s){int v{};std::string_view text(s);auto r=std::from_chars(text.data(),text.data()+text.size(),v);if(r.ec!=std::errc{}||r.ptr!=text.data()+text.size()||v<0)throw std::runtime_error("invalid integer");return v;}
void providers(Engine& e){e.add(scalar_cpu());e.add(simd_cpu());e.add(parallel_cpu());if(opencl_available())e.add_many(opencl_devices());}
void show_plan(const Plan& p){for(auto& t:p.tiles)std::cout<<"node="<<t.node<<" offset="<<t.offset<<" count="<<t.count<<" resource="<<t.resource<<" estimated_ns="<<t.estimated_ns<<" proof="<<(!t.proof.empty())<<"\n";}
}
int main(int argc,char** argv){
    try{
        std::string_view command=argc>1?argv[1]:"help";
        if(command=="serve"&&argc==4){ipc_serve(integer(argv[2]),integer(argv[3]),simd_cpu());return 0;}
        if(command=="inventory"&&argc==2){for(auto& r:inventory())std::cout<<r.id<<" "<<r.label<<" inventory-only\n";return 0;}
        if(command=="resource"&&argc==3){std::cout<<describe_resource(parse_resource(file(argv[2])));return 0;}
        if(command=="graph"&&argc==3){std::cout<<parse_program(file(argv[2])).dot();return 0;}
        if(command=="devices"&&argc==2){Engine e;providers(e);for(auto& r:e.resources())std::cout<<r.id<<" ("<<r.label<<") "<<r.memory_bytes<<" bytes\n";return 0;}
        if(command=="devices"&&argc==3&&std::string_view(argv[2])=="vulkan"){
            if(!vulkan_available())throw std::runtime_error("Vulkan support not built");
            for(auto& p:vulkan_devices())std::cout<<p.resource.id<<" ("<<p.resource.label<<") "
                <<(p.resource.access==AC_SIMULATED?"simulated":"runtime")<<"\n";
            return 0;
        }
        if(command=="devices"&&argc==3&&std::string_view(argv[2])=="cuda"){
            if(!cuda_available())throw std::runtime_error("CUDA support not built");
            for(auto& p:cuda_devices())std::cout<<p.resource.id<<" ("<<p.resource.label<<") runtime\n";
            return 0;
        }
        if(command=="plan"&&(argc==3||argc==4)){
            Engine e;Options o;if(argc==4)o.only_resource=argv[3];
            if(o.only_resource.starts_with("vulkan.")){
                if(!vulkan_available())throw std::runtime_error("Vulkan support not built");
                e.add_many(vulkan_devices());
            }else if(o.only_resource.starts_with("cuda.")){
                if(!cuda_available())throw std::runtime_error("CUDA support not built");
                e.add_many(cuda_devices());
            }else providers(e);
            show_plan(e.plan(parse_program(file(argv[2])),o));return 0;
        }
        if(command=="demo"&&argc==2){
            Engine e;e.add(scalar_cpu());e.add(simd_cpu());
            auto p=parse_program("computeir 1\ninput a u32 257\ninput b u32 257\nlet c mul a b\nlet total sum c\noutput total\n");
            Bindings bindings{{"a",Words(257)},{"b",Words(257,3)}};Word expected=0;
            for(std::size_t i=0;i<257;++i){bindings["a"][i]=Word(i);expected+=Word(i)*3;}
            Options o;o.tile_words=64;o.integer_proofs=true;auto plan=e.plan(p,o);auto result=e.run(p,plan,bindings,o);show_plan(plan);
            auto total=result.outputs.at("total").words.at(0);std::cout<<"result "<<total<<" expected "<<expected<<"\n";return total!=expected;
        }
        std::cout<<"archcompute devices [vulkan|cuda] | inventory | resource FILE | graph FILE | plan FILE [RESOURCE] | demo | serve READ_FD WRITE_FD\n";
        return command=="help"?0:2;
    }catch(const std::exception& e){std::cerr<<"archcompute: "<<e.what()<<"\n";return 1;}
}
