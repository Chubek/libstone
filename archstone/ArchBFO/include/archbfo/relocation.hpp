#pragma once
#include "writer.hpp"
namespace archbfo {
#if defined(__SIZEOF_INT128__)
using Wide=__int128_t;
#else
#error "ArchBFO relocation arithmetic requires compiler support for 128-bit integers"
#endif
inline U relocation_value(const Reloc& r,U symbol,I addend,U place){
    Wide value=Wide(r.s)*Wide(symbol)+Wide(r.a)*Wide(addend)+Wide(r.p)*Wide(place);
    unsigned bits=8*r.width;
    require(bits==8||bits==16||bits==32||bits==64,"invalid relocation width");
    Wide min=r.sign?-(Wide(1)<<(bits-1)):0;
    Wide max=r.sign?(Wide(1)<<(bits-1))-1:(Wide(1)<<bits)-1;
    require(value>=min&&value<=max,"relocation overflow");
    U out=static_cast<U>(value);if(bits<64)out&=(U(1)<<bits)-1;return out;
}
inline const Reloc& relocation(const Descriptor& d,U machine,U type){
    for(auto& r:d.relocations)if(r.machine==machine&&r.id==type)return r;
    throw Error("unsupported relocation type/machine");
}
inline Bytes apply_relocation(const Descriptor& d,View bytes,U offset,U machine,U type,U symbol,I addend,U place){
    auto& r=relocation(d,machine,type);auto value=relocation_value(r,symbol,addend,place);
    Bytes out(bytes.begin(),bytes.end());put(out,offset,r.width,value,d.endian);return out;
}
}
