#include "objchain.h"
int oc_fix(unsigned char *dst,size_t n,uint32_t type,uint64_t s,int64_t a,uint64_t p,OcError *e) {
    int w=oc_width(type);
    if(w<0) return oc_error(e,"unsupported x86-64 relocation %u",type);
    if((size_t)w>n) return oc_error(e,"truncated relocation field");
    /* ELF64 address arithmetic wraps at 64 bits before checking whether a
       narrower relocation reconstructs the result by zero/sign extension. */
    uint64_t bits=s+(uint64_t)a;
    if(type==R_X86_64_PC32 || type==R_X86_64_PLT32 || type==R_X86_64_PC64) bits-=p;
    if((type==R_X86_64_32 && bits>UINT32_MAX) ||
       ((type==R_X86_64_32S || type==R_X86_64_PC32 || type==R_X86_64_PLT32) &&
        bits>INT32_MAX && bits<UINT64_MAX-(uint64_t)INT32_MAX))
        return oc_error(e,"relocation %u overflows its field",type);
    for(int i=0;i<w;++i,bits>>=8) dst[i]=(unsigned char)bits;
    return 0;
}

static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24;
}
static void put(unsigned char *p,unsigned n,uint64_t v) {
    for(unsigned i=0;i<n;++i,v>>=8) p[i]=(unsigned char)v;
}
static int signed_fit(uint64_t v,unsigned n) {
    uint64_t max=(UINT64_C(1)<<(n-1))-1;
    return v<=max || v>=UINT64_MAX-max;
}
static int mixed_fit(uint64_t v,unsigned n) {
    return v< (UINT64_C(1)<<n) || signed_fit(v,n);
}
static int aarch64(unsigned char *d,size_t n,uint32_t t,uint64_t s,int64_t a,uint64_t p,OcError *e) {
    uint64_t v=s+(uint64_t)a, delta=v-p;
    int w=oc_target_width(EM_AARCH64,t);
    if(w<0 || (size_t)w>n) return oc_error(e,"unsupported or truncated AArch64 relocation %u",t);
    unsigned shift=0, bits=0; uint32_t mask=0, field=0;
    switch(t) {
    case R_AARCH64_NONE: return 0;
    case R_AARCH64_ABS64: put(d,8,v); return 0;
    case R_AARCH64_PREL64: put(d,8,delta); return 0;
    case R_AARCH64_ABS32: case R_AARCH64_ABS16:
        if(!mixed_fit(v,(unsigned)w*8)) goto overflow;
        put(d,(unsigned)w,v); return 0;
    case R_AARCH64_PREL32: case R_AARCH64_PREL16:
        if(!mixed_fit(delta,(unsigned)w*8)) goto overflow;
        put(d,(unsigned)w,delta); return 0;
    case R_AARCH64_CALL26: case R_AARCH64_JUMP26: bits=26; shift=0; break;
    case R_AARCH64_LD_PREL_LO19: case R_AARCH64_CONDBR19: bits=19; shift=5; break;
    case R_AARCH64_TSTBR14: bits=14; shift=5; break;
    case R_AARCH64_ADR_PREL_LO21:
    case R_AARCH64_ADR_PREL_PG_HI21:
    case R_AARCH64_ADR_PREL_PG_HI21_NC:
        if(t!=R_AARCH64_ADR_PREL_LO21)
            delta=((v&~UINT64_C(4095))-(p&~UINT64_C(4095)))>>12 |
                (((v&~UINT64_C(4095))-(p&~UINT64_C(4095)))>>63 ? UINT64_C(0xfff0000000000000):0);
        if(t!=R_AARCH64_ADR_PREL_PG_HI21_NC && !signed_fit(delta,21)) goto overflow;
        mask=UINT32_C(0x60ffffe0);
        field=(uint32_t)((delta&3)<<29 | ((delta>>2)&0x7ffff)<<5);
        break;
    case R_AARCH64_ADD_ABS_LO12_NC: case R_AARCH64_LDST8_ABS_LO12_NC: shift=0; goto low;
    case R_AARCH64_LDST16_ABS_LO12_NC: shift=1; goto low;
    case R_AARCH64_LDST32_ABS_LO12_NC: shift=2; goto low;
    case R_AARCH64_LDST64_ABS_LO12_NC: shift=3; goto low;
    case R_AARCH64_LDST128_ABS_LO12_NC: shift=4; goto low;
    low:
        if(v&((1u<<shift)-1)) goto overflow;
        mask=0x003ffc00; field=(uint32_t)(((v&4095)>>shift)<<10); break;
    default: return oc_error(e,"unsupported native AArch64 relocation %u",t);
    }
    if(bits) {
        if((delta&3) || !signed_fit(delta,bits+2)) goto overflow;
        mask=((1u<<bits)-1)<<shift;
        field=(uint32_t)(delta>>2)<<shift;
    }
    put(d,4,(get32(d)&~mask)|(field&mask)); return 0;
overflow: return oc_error(e,"AArch64 relocation %u overflows or is misaligned",t);
}
static int riscv(unsigned char *d,size_t n,uint32_t t,uint64_t s,int64_t a,uint64_t p,OcError *e) {
    uint64_t v=s+(uint64_t)a, delta=v-p;
    uint32_t insn, imm, hi;
    int w=oc_target_width(EM_RISCV,t);
    if(w<0 || (size_t)w>n) return oc_error(e,"unsupported or truncated RISC-V relocation %u",t);
    switch(t) {
    case R_RISCV_NONE: case R_RISCV_RELAX: return 0;
    case R_RISCV_64: put(d,8,v); return 0;
    case R_RISCV_32: if(!mixed_fit(v,32)) goto overflow; put(d,4,v); return 0;
    case R_RISCV_32_PCREL: if(!signed_fit(delta,32)) goto overflow; put(d,4,delta); return 0;
    case R_RISCV_BRANCH:
        if((delta&1) || !signed_fit(delta,13)) goto overflow;
        insn=get32(d)&0x01fff07f; imm=(uint32_t)delta;
        put(d,4,insn|((imm&0x1000)<<19)|((imm&0x7e0)<<20)|((imm&0x1e)<<7)|((imm&0x800)>>4)); return 0;
    case R_RISCV_JAL:
        if((delta&1) || !signed_fit(delta,21)) goto overflow;
        insn=get32(d)&0xfff; imm=(uint32_t)delta;
        put(d,4,insn|((imm&0x100000)<<11)|((imm&0x7fe)<<20)|((imm&0x800)<<9)|(imm&0xff000)); return 0;
    case R_RISCV_CALL: case R_RISCV_CALL_PLT:
        if((delta&1) || !signed_fit(delta,32) || !signed_fit(delta+0x800,32)) goto overflow;
        hi=(uint32_t)(delta+0x800)&0xfffff000;
        put(d,4,(get32(d)&0xfff)|hi);
        put(d+4,4,(get32(d+4)&0xfffff)|((uint32_t)delta<<20)); return 0;
    case R_RISCV_PCREL_HI20: v=delta; /* fall through */
    case R_RISCV_HI20:
        if(!signed_fit(v,32) || !signed_fit(v+0x800,32)) goto overflow;
        put(d,4,(get32(d)&0xfff)|((uint32_t)(v+0x800)&0xfffff000)); return 0;
    case R_RISCV_LO12_I:
        put(d,4,(get32(d)&0xfffff)|((uint32_t)v<<20)); return 0;
    case R_RISCV_LO12_S:
        imm=(uint32_t)v&4095;
        put(d,4,(get32(d)&0x01fff07f)|((imm&0xfe0)<<20)|((imm&31)<<7)); return 0;
    default: return oc_error(e,"unsupported native RISC-V relocation %u",t);
    }
overflow: return oc_error(e,"RISC-V relocation %u overflows or is misaligned",t);
}
int oc_fix_target(uint16_t machine,unsigned char *d,size_t n,uint32_t t,uint64_t s,int64_t a,uint64_t p,OcError *e) {
    switch(machine) {
    case EM_X86_64: return oc_fix(d,n,t,s,a,p,e);
    case EM_AARCH64: return aarch64(d,n,t,s,a,p,e);
    case EM_RISCV: return riscv(d,n,t,s,a,p,e);
    default: return oc_error(e,"unsupported relocation machine %u",machine);
    }
}
