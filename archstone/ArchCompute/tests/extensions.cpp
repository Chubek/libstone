#include <archcompute/compute.hpp>
#include <extens1bl.h>
#include <stdexcept>
#include <iostream>
using namespace archcompute;
int main(){
    Engine e;e.add(scalar_cpu());e.add(simd_cpu());
    auto p=parse_program("computeir 1\ninput a u32 9\ninput b u32 9\nlet c mul a b\noutput c\n");
    struct Script {unsigned lang;const char* body;};
    Script scripts[]={{EX1_CCAMR,"return extens1bl('compute.count')-1"},
        {EX1_LAZULI,"extens1bl('compute.count')-1"},
        {EX1_XTL,"expr {[extens1bl compute.count]-1}"},
        {EX1_MULL,"return extens1bl(\"compute.count\")-1;"}};
    unsigned tested=0;
    for(auto& s:scripts)if(ex1_available(static_cast<ex1_language>(s.lang))){
        Options o;o.choose=script_policy(s.lang,s.body);
        auto plan=e.plan(p,o);if(plan.tiles.front().resource!="cpu.simd")throw std::runtime_error("script did not select SIMD");
        auto result=e.run(p,plan,{{"a",Words(9,11)},{"b",Words(9,13)}},o);
        if(result.outputs.at("c").words!=Words(9,143))throw std::runtime_error("script-driven placement failed");
        ++tested;
    }
    if(!tested)throw std::runtime_error("no script backends tested");
    std::cout<<tested<<" actual Extens1bl interpreters tested\n";
}
