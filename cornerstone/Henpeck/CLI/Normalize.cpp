#include "Normalize.hpp"
#include "../Extraction/Normalize.hpp"
#include <iostream>
namespace fs=std::filesystem;
std::string read_file(const fs::path&,std::size_t);
void write_file(const fs::path&,const std::string&);
namespace henpeck::cli {
namespace {
namespace ex=Henpeck::extraction;
template<class Replay>
auto load_spine(const std::vector<NormalizeStep>& steps,std::size_t byte_limit,Replay replay){
    std::vector<ex::Elimination> spine;
    for (const auto& step : steps) {
        if (const auto* file=std::get_if<fs::path>(&step)) {
            auto bytes=read_file(*file,byte_limit);
            try{spine.emplace_back(replay(bytes).term());}
            catch(const Firestone::proof::Error& e){
                throw Firestone::proof::Error("invalid argument "+file->string()+": "+e.what(),e.status());
            }
        } else {
            using P=ex::Projection;
            spine.emplace_back(std::get<NormalizeProjection>(step)==NormalizeProjection::First?P::First:P::Second);
        }
    }
    return spine;
}
}

int normalize(const fs::path& file,const std::vector<NormalizeStep>& steps,const fs::path& output){
    namespace p=Firestone::proof;
    namespace ind=Henpeck::inductive;
    p::Limits limits;
    p::bounded(steps.size()<64,"normalization argument limit");
    auto source=read_file(file,limits.bytes);
    p::Budget inputs(limits);
    ex::NormalForm r;
    const bool extended=source.compare(0,5,"FHI1;")==0;
    if(extended){
        const auto f=ex::normalize_detail::checked(ind::check_serialized_with_budget(source,inputs));
        auto spine=load_spine(steps,limits.bytes,[&](std::string_view bytes){
            return ex::normalize_detail::replay(f,bytes,inputs);
        });
        r=ex::normal_form_spine(f,spine,limits);
        p::require(ex::verify_normal_form_spine(f,spine,r,limits),"normalization equality replay failed");
    }else{
        const auto f=ex::normalize_detail::replay_base(source,inputs);
        auto spine=load_spine(steps,limits.bytes,[&](std::string_view bytes){
            return ex::normalize_detail::replay(f,bytes,inputs);
        });
        r=ex::normal_form_spine(f,spine,limits);
        p::require(ex::verify_normal_form_spine(f,spine,r,limits),"normalization equality replay failed");
    }
    const std::string suffix=extended?".fhi":".fsd";
    const auto value=output/("value"+suffix),identity=output/("identity"+suffix);
    if(!fs::create_directory(output))throw p::Error("output directory already exists");
    try{
        write_file(value,r.value);
        write_file(identity,r.identity);
    }catch(...){
        std::error_code ignored;
        fs::remove(value,ignored);
        fs::remove(identity,ignored);
        fs::remove(output,ignored);
        throw;
    }
    std::cout<<"CHECKED normalized term and identity certificate\n";return 0;
}
}
