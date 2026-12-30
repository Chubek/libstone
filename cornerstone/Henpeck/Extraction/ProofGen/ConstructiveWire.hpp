#pragma once
#include "Constructive.hpp"

namespace Henpeck::proofgen {
namespace constructive_wire_detail {
inline std::string encode(const ConstructiveArtifact& artifact,Limits limits){
    wire_detail::Writer out("HPCG1;",limits);
    out.field(artifact.certificate);
    out.field(serialize(artifact.program,limits));
    bounded(artifact.erasure.size()<=limits.nodes,"constructive erasure record limit");
    out.count(artifact.erasure.size());
    for(const auto& record:artifact.erasure){
        out.field(record.reason);out.field(record.source_type);
    }
    return out.take();
}
inline ConstructiveArtifact decode(std::string_view input,Limits limits){
    wire_detail::Reader reader(input,"HPCG1;",limits);
    ConstructiveArtifact out;
    out.certificate=reader.field();
    out.program=Henpeck::proofgen::deserialize(reader.field(),limits);
    const auto n=reader.count(limits.nodes);
    for(std::size_t i=0;i<n;++i){
        reader.node(1);out.erasure.push_back({reader.field(),reader.field()});
    }
    reader.end();return out;
}
inline void canonical(std::string_view input,const ConstructiveArtifact& artifact,Limits limits){
    require(encode(artifact,limits)==input,"noncanonical constructive artifact");
}
}

// Both public directions re-run proof checking and extraction. Merely parsing
// the IR/trace never constitutes acceptance of a constructive artifact.
inline std::string serialize_constructive(const ConstructiveArtifact& artifact,Limits limits={}){
    constructive_detail::check_lowering(artifact,extract_constructive(artifact.certificate,limits));
    return constructive_wire_detail::encode(artifact,limits);
}
inline ConstructiveArtifact deserialize_constructive(std::string_view input,Limits limits={}){
    auto artifact=constructive_wire_detail::decode(input,limits);
    constructive_detail::check_lowering(artifact,extract_constructive(artifact.certificate,limits));
    constructive_wire_detail::canonical(input,artifact,limits);
    return artifact;
}
inline ConstructiveArtifact deserialize_constructive_for(const Henpeck::inductive::Signature& expected,
                                                           std::string_view input,Limits limits={}){
    auto artifact=constructive_wire_detail::decode(input,limits);
    constructive_detail::check_lowering(artifact,extract_constructive_for(expected,artifact.certificate,limits));
    constructive_wire_detail::canonical(input,artifact,limits);
    return artifact;
}
}
