#pragma once
#include "Verifier.hpp"
#include "TypedWire.hpp"
#include <charconv>
#include <type_traits>
namespace wetstone::semantic {
inline void emit_signature(std::ostream& out,const Signature& s){
    out<<s.variadic<<' '<<s.parameters.size()<<' ';emit_type(out,s.result);
    for(const auto& p:s.parameters)emit_type(out,p);
    out<<'\n';
}
// WIR3 is a versioned MODULE envelope; it does not change WIR1/WIR2
// functions or pretend that legacy read_any can discard module information.
inline std::string module_wire(const Module& m){
    verify_module(m);std::ostringstream out;
    out<<"WIR3 "<<std::quoted(m.name)<<'\n';
    const auto& l=m.layout;
    out<<static_cast<unsigned>(l.endian)<<' '<<l.max_scalar_alignment<<' '<<l.max_vector_alignment<<' '<<l.pointers.size()<<'\n';
    for(const auto& [space,p]:l.pointers)out<<space<<' '<<p.bits<<' '<<p.alignment<<'\n';
    for(const auto* table:{&l.integer_alignments,&l.floating_alignments}){
        out<<table->size()<<'\n';for(const auto& [bits,align]:*table)out<<bits<<' '<<align<<'\n';
    }
    out<<m.globals.size()<<'\n';
    for(const auto& [name,g]:m.globals){
        out<<std::quoted(name)<<' '<<g.address_space<<' '<<static_cast<unsigned>(g.linkage)<<' '<<g.read_only<<' '<<static_cast<unsigned>(g.initializer)<<' ';
        emit_type(out,g.type);out<<g.bytes.size();
        for(auto byte:g.bytes)out<<' '<<static_cast<unsigned>(byte);
        out<<'\n';
    }
    out<<m.externals.size()<<'\n';
    for(const auto& [name,e]:m.externals){
        out<<std::quoted(name)<<' '<<bool(e.assumed_effects)<<' '<<(e.assumed_effects?e.assumed_effects->bits:0)<<'\n';
        emit_signature(out,e.signature);
    }
    out<<m.functions.size()<<'\n';
    for(const auto& [name,def]:m.functions){
        out<<std::quoted(name)<<' '<<static_cast<unsigned>(def.linkage)<<'\n';
        emit_signature(out,def.signature);auto f=typed_wire(def.function);
        out<<f.size()<<'\n'<<f;
    }
    if(!out)throw std::runtime_error("WIR3 output failed");
    return out.str();
}
namespace detail {
class ModuleReader {
    std::istringstream in;
    std::size_t budget,max_bytes;
    static void require(bool ok){if(!ok)throw std::invalid_argument("malformed WIR3");}
    template<class T> T integer(){
        static_assert(std::is_unsigned_v<T>);
        std::string token;require(bool(in>>token)&&!token.empty());T result{};
        auto [end,error]=std::from_chars(token.data(),token.data()+token.size(),result);
        require(error==std::errc{}&&end==token.data()+token.size());return result;
    }
    bool flag(){auto n=integer<unsigned>();require(n<=1);return n!=0;}
    void spend(std::size_t n){if(n>budget)throw std::length_error("WIR3 decode item budget");budget-=n;}
    std::size_t count(){auto n=integer<std::size_t>();spend(n);return n;}
    std::string quoted(){
        in>>std::ws;require(in.peek()=='"');std::string result;require(bool(in>>std::quoted(result)));return result;
    }
    Type type(unsigned depth=0){
        if(depth>128)throw std::length_error("WIR3 type depth");
        spend(1);auto k=integer<unsigned>();require(k<=static_cast<unsigned>(Kind::Void));
        Type t;t.kind=static_cast<Kind>(k);t.bits=integer<unsigned>();t.signed_integer=flag();
        t.address_space=integer<unsigned>();t.count=integer<std::size_t>();
        auto children=integer<std::size_t>();require(children<=budget);
        for(std::size_t n=0;n<children;++n)t.members.push_back(type(depth+1));
        return t;
    }
    Signature signature(){
        Signature s;s.variadic=flag();auto n=count();s.result=type();
        for(std::size_t k=0;k<n;++k)s.parameters.push_back(type());
        return s;
    }
    Linkage linkage(){auto v=integer<unsigned>();require(v<=static_cast<unsigned>(Linkage::External));return static_cast<Linkage>(v);}
    DataLayout layout(){
        DataLayout l;l.pointers.clear();auto e=integer<unsigned>();require(e<=static_cast<unsigned>(Endian::Big));
        l.endian=static_cast<Endian>(e);l.max_scalar_alignment=integer<std::uint64_t>();l.max_vector_alignment=integer<std::uint64_t>();
        auto n=count();for(std::size_t i=0;i<n;++i){
            auto space=integer<unsigned>();PointerLayout p{integer<unsigned>(),integer<std::uint64_t>()};
            require(l.pointers.emplace(space,p).second);
        }
        for(auto* table:{&l.integer_alignments,&l.floating_alignments}){
            n=count();for(std::size_t i=0;i<n;++i){auto bits=integer<unsigned>();auto a=integer<std::uint64_t>();require(table->emplace(bits,a).second);}
        }
        l.validate();return l;
    }
public:
    ModuleReader(std::string_view wire,std::size_t items,std::size_t bytes):in(std::string(wire)),budget(items),max_bytes(bytes){}
    Module read(){
        std::string magic;require(bool(in>>magic)&&magic=="WIR3");Module m;m.name=quoted();m.layout=layout();
        auto n=count();for(std::size_t i=0;i<n;++i){
            auto name=quoted();Global g;g.address_space=integer<unsigned>();g.linkage=linkage();g.read_only=flag();
            auto init=integer<unsigned>();require(init<=static_cast<unsigned>(Initializer::Bytes));g.initializer=static_cast<Initializer>(init);
            g.type=type();auto bytes=count();
            for(std::size_t k=0;k<bytes;++k){auto byte=integer<unsigned>();require(byte<=255);g.bytes.push_back(static_cast<std::uint8_t>(byte));}
            require(m.globals.emplace(std::move(name),std::move(g)).second);
        }
        n=count();for(std::size_t i=0;i<n;++i){
            auto name=quoted();auto has=flag();auto effect=integer<std::uint32_t>();require(has||!effect);
            External e;e.signature=signature();if(has)e.assumed_effects=EffectSet{effect};
            require(m.externals.emplace(std::move(name),std::move(e)).second);
        }
        n=count();for(std::size_t i=0;i<n;++i){
            auto name=quoted();DefinitionFunction d;d.linkage=linkage();d.signature=signature();
            auto bytes=integer<std::size_t>();
            require(bytes<=max_bytes&&bytes<=std::size_t(std::numeric_limits<std::streamsize>::max())&&in.get()=='\n');
            // Check remaining bytes before allocating the framed subdocument.
            auto start=in.tellg();require(start>=0);in.seekg(0,std::ios::end);auto end=in.tellg();require(end>=start&&bytes<=static_cast<std::size_t>(end-start));in.seekg(start);
            std::string body(bytes,'\0');require(bool(in.read(body.data(),static_cast<std::streamsize>(bytes))));
            d.function=read_typed_budgeted(body,budget,max_bytes);
            require(m.functions.emplace(std::move(name),std::move(d)).second);
        }
        in>>std::ws;require(in.eof());verify_module(m);return m;
    }
};
}
inline Module read_module(std::string_view wire,std::size_t budget=1000000,std::size_t max_bytes=64*1024*1024){
    if(wire.size()>max_bytes)throw std::length_error("WIR3 byte budget");
    return detail::ModuleReader(wire,budget,max_bytes).read();
}
}
