#pragma once
#include "core.hpp"
#include <utility>

namespace archbfo {

// Resolve a PE RVA to its file-backed range. Raw padding is file-backed;
// zero-filled virtual tails are not.
inline std::pair<U,U> pe_file_range(View bytes, U rva, U& gas) {
    auto word = [&](U at, unsigned width) { return read(bytes,at,width,Endian::little); };
    U coff = word(60,4)+4;
    U optional = coff+20;
    U section_table = optional+word(coff+16,2);
    U headers = word(optional+60,4);
    U sections = word(coff+2,2);
    require(rva<=UINT32_MAX,"PE RVA exceeds 32 bits");
    if (rva<headers) {
        (void)slice(bytes,0,headers);
        return {rva,headers-rva};
    }
    (void)slice(bytes,section_table,sections*40);
    for (U index=0; index<sections; ++index) {
        require(gas,"PE RVA lookup budget exhausted");
        --gas;
        U row=section_table+index*40;
        U address=word(row+12,4), length=word(row+16,4), offset=word(row+20,4);
        if (offset && rva>=address && rva-address<length) {
            (void)slice(bytes,offset,length);
            U delta=rva-address;
            return {offset+delta,length-delta};
        }
    }
    throw Error("PE RVA is not file-backed");
}

inline U pe_pointer_count(View bytes, U rva, U width, U& gas) {
    require(width==4 || width==8,"invalid PE pointer width");
    auto [offset,length]=pe_file_range(bytes,rva,gas);
    for (U index=0; index<length/width; ++index) {
        require(gas,"PE pointer scan budget exhausted");
        --gas;
        if (!read(bytes,offset+index*width,static_cast<unsigned>(width),Endian::little))
            return index;
    }
    throw Error("unterminated PE pointer array");
}

}
