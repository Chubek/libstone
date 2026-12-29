#include "Replay.hpp"
#include <fstream>
#include <iostream>

namespace chicken = Henpeck::ChickenML;
namespace proof = Firestone::proof;

static std::string read_bounded(std::istream &input, std::size_t limit) {
    std::string result;
    char buffer[8192];
    while(input){
        const auto remaining = limit - result.size();
        const auto read_size = std::min(remaining, sizeof buffer - 1) + 1;
        input.read(buffer, static_cast<std::streamsize>(read_size));
        const auto n=static_cast<std::size_t>(input.gcount());
        proof::bounded(n<=remaining,"input exceeds ChickenML replay limit");
        result.append(buffer,n);
    }
    proof::require(input.eof()&&!input.bad(),"input read failed");
    return result;
}
static std::string read_file(const char* path,std::size_t limit) {
    std::ifstream input(path,std::ios::binary);
    proof::require(bool(input),"cannot open input file");
    return read_bounded(input,limit);
}

int main(int argc,char** argv) {
    try {
        if(argc!=4 || (std::string_view(argv[1])!="describe"&&std::string_view(argv[1])!="prove")) {
            std::cerr<<"usage: chicken-replay describe|prove THEORY.fst GOAL.fsg\n"
                       "describe writes a goal snapshot; prove reads a candidate plan on stdin and writes a certificate.\n";
            return 2;
        }
        proof::Limits limits;
        const auto theory=proof::deserialize_theory(read_file(argv[2],limits.bytes),limits);
        const auto goal=chicken::decode_goal(read_file(argv[3],limits.bytes),limits);
        if(std::string_view(argv[1])=="describe"){
            proof::Budget budget(limits);
            theory.validate(goal,budget);
            std::cout << chicken::encode_snapshot(chicken::snapshot(goal, limits));
        }else{
            // Default axiom policy: explicit non-foundational axioms are denied.
            auto result=chicken::replay(theory,goal,read_bounded(std::cin,chicken::plan_bytes),{},limits);
            if(!result){std::cerr<<"ChickenML plan failed or left goals open\n";return 1;}
            std::cout<<proof::serialize(*result,limits);
        }
        if(!std::cout.flush())throw proof::Error("output write failed");
        return 0;
    } catch (const proof::Error& e){
        std::cerr << "chicken-replay: " << proof::status_name(e.status()) << ": " << e.what() << '\n';
        return 1;
    } catch (const std::exception& e){std::cerr<<"chicken-replay: "<<e.what()<<'\n';return 1;}
}
