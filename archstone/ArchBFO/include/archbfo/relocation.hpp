#pragma once
#include "writer.hpp"
namespace archbfo {
#if defined(__SIZEOF_INT128__)
using Wide=__int128_t;
#else
#error "ArchBFO relocation arithmetic requires compiler support for 128-bit integers"
#endif
inline U relocation_mask(const Reloc& r){
    require(r.width==1||r.width==2||r.width==4||r.width==8,"invalid relocation word width");
    switch(r.field){
    case RelocField::plain:return r.width==8?~U(0):(U(1)<<(8*r.width))-1;
    case RelocField::a64_branch26:return 0x03ffffff;
    case RelocField::a64_imm19:return 0x00ffffe0;
    case RelocField::a64_imm14:return 0x0007ffe0;
    case RelocField::a64_adr21:case RelocField::a64_page21:return 0x60ffffe0;
    case RelocField::a64_lo12:return 0x003ffc00;
    case RelocField::rv_branch:case RelocField::rv_lo12s:return 0xfe000f80;
    case RelocField::rv_jal:case RelocField::rv_hi20:return 0xfffff000;
    case RelocField::rv_lo12i:return 0xfff00000;
    case RelocField::rv_call:return 0xfff00000fffff000ULL;
    }throw Error("unknown relocation field");
}
inline void validate_relocation_template(const Reloc& r,U word){
    // Reject a split/scaled fixup placed on an unrelated opcode. The bit
    // masks below are independent of relocation-value bits.
    switch(r.field){
    case RelocField::plain:return;
    case RelocField::a64_branch26:
        require((word&0x7c000000)==0x14000000,"AArch64 branch26 opcode mismatch");
        if(r.name=="R_AARCH64_CALL26")require((word&0x80000000)!=0,"AArch64 CALL26 requires BL");
        if(r.name=="R_AARCH64_JUMP26")require((word&0x80000000)==0,"AArch64 JUMP26 requires B");
        return;
    case RelocField::a64_imm19:{
        bool literal=(word&0x3b000000)==0x18000000;
        bool branch=(word&0xff000010)==0x54000000||(word&0x7e000000)==0x34000000;
        require(r.name=="R_AARCH64_LD_PREL_LO19"?literal:branch,"AArch64 imm19 opcode mismatch");return;}
    case RelocField::a64_imm14:require((word&0x7e000000)==0x36000000,"AArch64 imm14 opcode mismatch");return;
    case RelocField::a64_adr21:require((word&0x9f000000)==0x10000000,"AArch64 ADR opcode mismatch");return;
    case RelocField::a64_page21:require((word&0x9f000000)==0x90000000,"AArch64 ADRP opcode mismatch");return;
    case RelocField::a64_lo12:require((word&0x7fc00000)==0x11000000,"AArch64 ADD low12 opcode mismatch");return;
    case RelocField::rv_branch:{U cc=(word>>12)&7;require((word&127)==0x63&&cc!=2&&cc!=3,"RISC-V branch opcode mismatch");return;}
    case RelocField::rv_jal:require((word&127)==0x6f,"RISC-V JAL opcode mismatch");return;
    case RelocField::rv_hi20:require((word&127)==0x17,"RISC-V AUIPC opcode mismatch");return;
    case RelocField::rv_lo12i:{U op=word&127;require(op==0x03||op==0x13||op==0x67,"RISC-V I-type low12 opcode mismatch");return;}
    case RelocField::rv_lo12s:require((word&127)==0x23,"RISC-V store low12 opcode mismatch");return;
    case RelocField::rv_call:{U hi=word>>32;require((word&127)==0x17&&(hi&0x707f)==0x67&&((word>>7)&31)==((hi>>15)&31),"RISC-V CALL requires AUIPC/JALR pair");return;}
    }throw Error("unknown relocation field");
}
inline U fit_relocation(Wide value,unsigned bits,bool sign){
    require(bits>0&&bits<=64,"invalid relocation bit width");
    Wide min=sign?-(Wide(1)<<(bits-1)):0;
    Wide max=sign?(Wide(1)<<(bits-1))-1:(Wide(1)<<bits)-1;
    require(value>=min&&value<=max,"relocation overflow");
    U out=static_cast<U>(value);if(bits<64)out&=(U(1)<<bits)-1;return out;
}
inline U relocation_field_value(const Reloc& r,Wide v){
    U x=0;
    switch(r.field){
    case RelocField::plain:return fit_relocation(v,8*r.width,r.sign);
    case RelocField::a64_branch26:case RelocField::a64_imm19:case RelocField::a64_imm14:
        require(v%4==0,"relocation alignment");
        return r.field==RelocField::a64_branch26?fit_relocation(v/4,26,true):
            fit_relocation(v/4,r.field==RelocField::a64_imm19?19:14,true)<<5;
    case RelocField::a64_adr21:case RelocField::a64_page21:
        x=fit_relocation(v,21,true);return ((x&3)<<29)|((x>>2)<<5);
    case RelocField::a64_lo12:return (U(v)&0xfff)<<10;
    case RelocField::rv_branch:
        require(v%2==0,"relocation alignment");x=fit_relocation(v,13,true);
        return ((x&0x1000)<<19)|((x&0x7e0)<<20)|((x&0x1e)<<7)|((x&0x800)>>4);
    case RelocField::rv_jal:
        require(v%2==0,"relocation alignment");x=fit_relocation(v,21,true);
        return ((x&0x100000)<<11)|((x&0x7fe)<<20)|((x&0x800)<<9)|(x&0xff000);
    case RelocField::rv_hi20:return fit_relocation((v+0x800)>>12,20,true)<<12;
    case RelocField::rv_lo12i:return (U(v)&0xfff)<<20;
    case RelocField::rv_lo12s:x=U(v)&0xfff;return ((x&0xfe0)<<20)|((x&0x1f)<<7);
    case RelocField::rv_call:
        require(v%2==0,"relocation alignment");
        return (fit_relocation((v+0x800)>>12,20,true)<<12)|((U(v)&0xfff)<<52);
    }throw Error("unknown relocation field");
}
inline U relocation_value(const Reloc& r,U symbol,I addend,U place){
    // These records name the AUIPC anchor, not the target. An isolated
    // relocation cannot infer the corresponding high relocation's S+A.
    require(r.field!=RelocField::rv_lo12i&&r.field!=RelocField::rv_lo12s,"paired RISC-V relocation requires high-site context");
    Wide value=Wide(r.s)*Wide(symbol)+Wide(r.a)*Wide(addend)+Wide(r.p)*Wide(place)-Wide(r.bias);
    if(r.field==RelocField::a64_page21){
        Wide target=Wide(symbol)+addend;
        require(target>=0&&target<=Wide(~U(0)),"relocation address overflow");
        value=(target>>12)-(Wide(place)>>12);
    }
    if(r.field==RelocField::a64_lo12)require(value>=0&&value<=Wide(~U(0)),"relocation address overflow");
    return relocation_field_value(r,value);
}
inline U paired_relocation_value(const Reloc& low,const Reloc& high,U symbol,I addend,U high_place){
    require((low.field==RelocField::rv_lo12i||low.field==RelocField::rv_lo12s)&&high.field==RelocField::rv_hi20&&low.machine==high.machine,"invalid paired relocation kinds");
    Wide delta=Wide(symbol)+addend-Wide(high_place);
    (void)relocation_value(high,symbol,addend,high_place);
    return relocation_field_value(low,delta);
}
inline const Reloc& relocation(const Descriptor& d,U machine,U type){
    for(auto& r:d.relocations)if(r.machine==machine&&r.id==type)return r;
    throw Error("unsupported relocation type/machine");
}
inline Bytes apply_relocation(const Descriptor& d,View bytes,U offset,U machine,U type,U symbol,I addend,U place){
    auto& r=relocation(d,machine,type);auto value=relocation_value(r,symbol,addend,place);
    U old=read(bytes,offset,r.width,d.endian);validate_relocation_template(r,old);Bytes out(bytes.begin(),bytes.end());
    put(out,offset,r.width,(old&~relocation_mask(r))|value,d.endian);return out;
}
}
