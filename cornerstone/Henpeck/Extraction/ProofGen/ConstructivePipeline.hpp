#pragma once
#include "Pipeline.hpp"
namespace Henpeck::proofgen {
struct ConstructivePipeline { ConstructiveArtifact source; Compilation compilation; };
inline ConstructivePipeline constructive_pipeline(std::string_view proof,std::string_view target,const TargetRegistry& r,Limits l={}){
    auto source=extract_constructive(proof,l);auto c=compile_to(source.program,target,r,l);return {std::move(source),std::move(c)};
}
inline bool replay_constructive_pipeline(std::string_view expected,const ConstructivePipeline& a,const TargetRegistry& r,Limits l={}){
    return replay_constructive(expected,a.source,l)&&replay_compilation(a.source.program,a.compilation,r,l);
}
inline bool replay_constructive_pipeline(std::string_view expected,std::string_view target,const ConstructivePipeline& a,
                                         const TargetRegistry& r,Limits l={}){
    return a.compilation.target.target==target&&replay_constructive_pipeline(expected,a,r,l);
}
inline std::string serialize_constructive_pipeline(const ConstructivePipeline& a,Limits l={}){
    wire_detail::Writer w("HPCP1;",l);w.field(serialize_constructive(a.source,l));w.field(serialize_compilation(a.compilation,l));return w.take();
}
inline ConstructivePipeline load_constructive_pipeline(std::string_view bytes,std::string_view expected,const TargetRegistry& r,Limits l={}){
    wire_detail::Reader reader(bytes,"HPCP1;",l);auto source=deserialize_constructive(reader.field(),l);
    auto c=deserialize_compilation(reader.field(),l);reader.end();ConstructivePipeline a{std::move(source),std::move(c)};
    require(replay_constructive_pipeline(expected,a,r,l)&&serialize_constructive_pipeline(a,l)==bytes,"constructive pipeline replay failed");return a;
}
}
