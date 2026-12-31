#pragma once
#include "SemanticIR.hpp"
#include "Wire.hpp"
#include <functional>
#include <string_view>
#include <sstream>
namespace wetstone::semantic {
inline void emit_type(std::ostream& out,const Type& t){
    out<<static_cast<unsigned>(t.kind)<<' '<<t.bits<<' '<<t.signed_integer<<' '<<t.address_space<<' '<<t.count<<' '<<t.members.size()<<' ';
    for(const auto& child:t.members)emit_type(out,child);
}
inline std::string typed_wire(const Function& f){
    f.validate();std::ostringstream body;write(body,f.body);std::ostringstream out;
    auto b=body.str();out<<"WIR2 "<<b.size()<<'\n'<<b;
    out<<f.types.size()<<'\n';
    for(const auto& [id,t]:f.types){out<<id<<' ';emit_type(out,t);out<<'\n';}
    out<<f.metadata.size()<<'\n';
    for(const auto& [site,m]:f.metadata){
        out<<site.block<<' '<<site.index<<' '<<std::quoted(m.file)<<' '<<m.line<<' '<<m.column<<' '
           <<static_cast<unsigned>(m.overflow)<<' '<<static_cast<unsigned>(m.atomic)<<' ';
        auto emit_optional=[&](auto v){out<<bool(v)<<' '<<v.value_or(0)<<' ';};
        emit_optional(m.memory_in);emit_optional(m.memory_out);emit_optional(m.exceptional_target);
        out<<std::quoted(m.provenance)<<' '<<m.expansion.size();
        for(const auto& e:m.expansion)out<<' '<<std::quoted(e);
        out<<'\n';
    }return out.str();
}
inline Function read_typed_budgeted(std::string_view wire,std::size_t& budget,std::size_t max_bytes=16*1024*1024){
    auto require=[](bool ok){if(!ok)throw std::invalid_argument("malformed WIR2");};
    require(wire.size()<=max_bytes);
    std::istringstream in{std::string(wire)};
    std::string magic;std::size_t bytes;
    require(bool(in>>magic>>bytes)&&magic=="WIR2"&&bytes<=wire.size()&&in.get()=='\n');
    std::string b(bytes,'\0');require(bool(in.read(b.data(),static_cast<std::streamsize>(bytes))));
    std::istringstream body(b);Function f;f.body=read_budgeted(body,budget);
    auto spend=[&](std::size_t n){require(n<=budget);budget-=n;};
    std::function<Type(unsigned)> ty=[&](unsigned depth){
        require(depth<=128);spend(1);unsigned kind;Type t;std::size_t children;
        require(bool(in>>kind>>t.bits>>t.signed_integer>>t.address_space>>t.count>>children)&&kind<=static_cast<unsigned>(Kind::Void)&&children<=budget);
        t.kind=static_cast<Kind>(kind);for(std::size_t i=0;i<children;++i)t.members.push_back(ty(depth+1));return t;
    };
    std::size_t count;require(bool(in>>count)&&count<=budget);
    for(std::size_t i=0;i<count;++i){ir::ValueId id;require(bool(in>>id));require(f.types.emplace(id,ty(0)).second);}
    require(bool(in>>count));spend(count);
    for(std::size_t i=0;i<count;++i){
        Site site;Metadata m;unsigned overflow,atomic;
        require(bool(in>>site.block>>site.index>>std::quoted(m.file)>>m.line>>m.column>>overflow>>atomic)&&overflow<=static_cast<unsigned>(Overflow::Undefined)&&atomic<=static_cast<unsigned>(Ordering::Consume));
        m.overflow=static_cast<Overflow>(overflow);m.atomic=static_cast<Ordering>(atomic);
        auto opt=[&](){bool has;unsigned v;require(bool(in>>has>>v));return has?std::optional<unsigned>(v):std::nullopt;};
        m.memory_in=opt();m.memory_out=opt();m.exceptional_target=opt();std::size_t n;
        require(bool(in>>std::quoted(m.provenance)>>n));spend(n);
        for(std::size_t k=0;k<n;++k){std::string e;require(bool(in>>std::quoted(e)));m.expansion.push_back(std::move(e));}
        require(f.metadata.emplace(site,std::move(m)).second);
    }
    in>>std::ws;require(in.eof());f.validate();return f;
}
inline Function read_typed(std::string_view wire,std::size_t budget=1000000,std::size_t max_bytes=16*1024*1024){
    return read_typed_budgeted(wire,budget,max_bytes);
}
inline Function read_any(std::istream& in,std::size_t budget=1000000,std::size_t max_bytes=16*1024*1024){
    std::string bytes;char chunk[4096];
    while(in){in.read(chunk,sizeof(chunk));auto n=static_cast<std::size_t>(in.gcount());
        if(n>max_bytes-bytes.size())throw std::invalid_argument("IR byte budget exceeded");bytes.append(chunk,n);}
    if(!in.eof())throw std::invalid_argument("IR input failed");
    if(bytes.starts_with("WIR2 "))return read_typed(bytes,budget,max_bytes);
    std::istringstream legacy(bytes);return lift(read(legacy,budget));
}

}
