#ifndef MLVM_AMD64_SYSV_ABI_EMIT_HPP
#define MLVM_AMD64_SYSV_ABI_EMIT_HPP
#include "amd64_abi.hpp"

namespace mlvm::bekern::detail::amd64_sysv {
// A compiler-facing, intentionally explicit call boundary. Values live in
// fixed frame-pointer slots; no parallel register-copy or hidden live-value
// assumptions are made. The enclosing allocator must spill caller-saved
// values before a call and save the hidden result pointer at function entry.
struct Emitter {
    Value lines=array();
    unsigned count=0;
    void line(std::string text) {
        if(++count>65536) throw std::invalid_argument("AMD64 ABI emission work limit");
        auto rec=object();put(rec.get(),"text",string(text));push(lines.get(),std::move(rec));
    }
};
struct Register {
    std::string_view q,d,w,b;
};
inline Register gp(std::string_view q) {
    constexpr Register regs[]={{"rax","eax","ax","al"},{"rdx","edx","dx","dl"},
        {"rdi","edi","di","dil"},{"rsi","esi","si","sil"},{"rcx","ecx","cx","cl"},
        {"r8","r8d","r8w","r8b"},{"r9","r9d","r9w","r9b"},
        {"r10","r10d","r10w","r10b"},{"r11","r11d","r11w","r11b"}};
    for(auto r:regs) if(r.q==q) return r;
    throw std::invalid_argument("unsupported AMD64 ABI transfer register");
}
inline std::string reg(Register r,size_t size) {
    switch(size) {
    case 1:return std::string(r.b);case 2:return std::string(r.w);
    case 4:return std::string(r.d);case 8:return std::string(r.q);
    }
    throw std::invalid_argument("invalid AMD64 ABI move size");
}
inline std::string addr(std::string_view base,long long offset) {
    std::string r="["+std::string(base);
    if(offset<0) r+=" - "+std::to_string(-offset);
    else if(offset>0) r+=" + "+std::to_string(offset);
    return r+"]";
}
inline std::string mem(size_t size,std::string_view base,long long offset) {
    std::string prefix;
    switch(size){
    case 1:prefix="BYTE PTR ";break;case 2:prefix="WORD PTR ";break;
    case 4:prefix="DWORD PTR ";break;case 8:prefix="QWORD PTR ";break;
    default:throw std::invalid_argument("invalid AMD64 ABI transfer size");
    }
    return prefix+addr(base,offset);
}
inline bool ordinary(size_t s) {return s==1||s==2||s==4||s==8;}
inline void load_gp(Emitter &e,std::string_view dest,std::string_view base,long long off,size_t s) {
    const auto d=gp(dest);
    if(s==1||s==2) e.line("movzx "+reg(d,4)+", "+mem(s,base,off));
    else if(s==4||s==8) e.line("mov "+reg(d,s)+", "+mem(s,base,off));
    else {
        // Odd-sized aggregate chunks must not read beyond the object's end.
        if(!s||s>8) throw std::invalid_argument("invalid AMD64 ABI register chunk");
        const auto tmp=gp(dest=="r10"?"r11":"r10");
        e.line("xor "+reg(d,4)+", "+reg(d,4));
        for(size_t i=0;i<s;++i) {
            e.line("movzx "+reg(tmp,4)+", "+mem(1,base,off+static_cast<long long>(i)));
            if(i) e.line("shl "+reg(tmp,8)+", "+std::to_string(i*8));
            e.line("or "+reg(d,8)+", "+reg(tmp,8));
        }
    }
}
inline void store_gp(Emitter &e,std::string_view source,std::string_view base,long long off,size_t s) {
    auto r=gp(source);
    if(ordinary(s)) e.line("mov "+mem(s,base,off)+", "+reg(r,s));
    else {
        if(!s||s>8) throw std::invalid_argument("invalid AMD64 ABI register chunk");
        const auto tmp=gp(source=="r10"?"r11":"r10");
        e.line("mov "+reg(tmp,8)+", "+reg(r,8));
        for(size_t i=0;i<s;++i) {
            e.line("mov "+mem(1,base,off+static_cast<long long>(i))+", "+reg(tmp,1));
            if(i+1<s)e.line("shr "+reg(tmp,8)+", 8");
        }
    }
}
inline void load_piece(Emitter &e,std::string_view dest,long long off,size_t s) {
    if(!dest.starts_with("xmm")) return load_gp(e,dest,"rbp",off,s);
    const auto d=std::string(dest);
    if(s==4) e.line("movd "+d+", "+mem(4,"rbp",off));
    else if(s==8) e.line("movq "+d+", "+mem(8,"rbp",off));
    else {
        load_gp(e,"r10","rbp",off,s);
        e.line("movq "+d+", r10");
    }
}
inline void store_piece(Emitter &e,std::string_view dest,long long off,size_t s) {
    if(!dest.starts_with("xmm")) return store_gp(e,dest,"rbp",off,s);
    const auto d=std::string(dest);
    if(s==4) e.line("movd "+mem(4,"rbp",off)+", "+d);
    else if(s==8) e.line("movq "+mem(8,"rbp",off)+", "+d);
    else {
        e.line("movq r10, "+d);
        store_gp(e,"r10","rbp",off,s);
    }
}
inline void copy(Emitter &e,std::string_view dst,long long d,std::string_view src,long long s,size_t count) {
    for(size_t i=0;i<count;) {
        const auto n=count-i>=8?8:count-i>=4?4:count-i>=2?2:1;
        const auto r=reg(gp("r10"),n);
        e.line("mov "+r+", "+mem(n,src,s+static_cast<long long>(i)));
        e.line("mov "+mem(n,dst,d+static_cast<long long>(i))+", "+r);i+=n;
    }
}
inline size_t frame_size(const mlvm_k_value *p) {
    const auto f=number(get(p,"frame_size"),"frame_size",0x7ffffff0);
    if(f%16) throw std::invalid_argument("AMD64 ABI frame size must be 16-byte aligned");
    return f;
}
inline long long slot(const mlvm_k_value *v,size_t n,size_t frame) {
    if(!kind(v,MLVM_K_INTEGER) || !n) throw std::invalid_argument("AMD64 ABI requires an explicit frame slot");
    const auto off=v->as.integer;
    if(off>=0||off < -static_cast<long long>(frame)||off+static_cast<long long>(n)>0)
        throw std::invalid_argument("AMD64 ABI frame slot lies outside the allocated frame");
    return off;
}
inline long long aligned_slot(const mlvm_k_value *v,size_t n,size_t a,size_t frame) {
    const auto off=slot(v,n,frame);
    if(!a || off%static_cast<long long>(a))
        throw std::invalid_argument("AMD64 ABI frame slot violates declared alignment");
    return off;
}
inline bool symbol(std::string_view t) {
    if(t.empty()||t.size()>1024) return false;
    auto first=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'||c=='.';};
    if(!first(t.front()))return false;
    for(char c:t) if(!first(c)&&!(c>='0'&&c<='9')) return false;
    // Intel-syntax CALL rax is indirect, not a call to a symbol named rax.
    // Reject register and operand-keyword spellings rather than changing the
    // requested call's meaning. A frontend can mangle such symbols.
    std::string lower(t);
    for(char &c:lower) if(c>='A'&&c<='Z') c=static_cast<char>(c-'A'+'a');
    constexpr std::string_view reserved[]={".","rax","eax","ax","al","ah","rbx","ebx","bx","bl","bh",
        "rcx","ecx","cx","cl","ch","rdx","edx","dx","dl","dh","rsi","esi","si","sil",
        "rdi","edi","di","dil","rsp","esp","sp","spl","rbp","ebp","bp","bpl","rip","eip","ip",
        "cs","ds","es","ss","fs","gs","st","flags","eflags","rflags","ptr","offset","flat",
        "byte","word","dword","qword","tbyte","xmmword","ymmword","zmmword","short","near","far"};
    if(std::find(std::begin(reserved),std::end(reserved),lower)!=std::end(reserved)) return false;
    for(auto prefix:{"r","xmm","ymm","zmm","mm","st","cr","dr","k","bnd","tmm"}) {
        auto rest=std::string_view(lower);
        if(!rest.starts_with(prefix))continue;
        rest.remove_prefix(std::string_view(prefix).size());
        if(std::string_view(prefix)=="r"&&!rest.empty()&&
           (rest.back()=='b'||rest.back()=='w'||rest.back()=='d')) rest.remove_suffix(1);
        if(!rest.empty()&&std::all_of(rest.begin(),rest.end(),[](char c){return c>='0'&&c<='9';}))
            return false;
    }
    return true;
}
inline size_t plan_number(const mlvm_k_value *v,std::string_view name) {
    return number(get(v,name),name,64u*max_size);
}
template<class F> inline void for_pieces(const mlvm_k_value *v,long long off,F action) {
    for(const auto *p:items(get(v,"pieces"))) {
        action(text(get(p,"register")),off+static_cast<long long>(plan_number(p,"offset")),
               plan_number(p,"size"));
    }
}
inline Value assign_entry(const mlvm_k_value *payload) {
    const auto frame=frame_size(payload);
    auto plan=assign(payload);
    if(flag(get(plan.get(),"variadic"),"variadic"))
        throw std::invalid_argument("AMD64 ABI variadic function entry and va_start are not implemented");
    const auto *args=get(payload,"args");if(!args)args=get(payload,"arguments");
    const auto rows=items(get(plan.get(),"arguments"));
    const auto values=items(args);
    const auto *ret=get(plan.get(),"return_location");
    const bool indirect=text(get(ret,"kind"))=="indirect";
    Emitter e;
    std::vector<std::pair<long long,long long>> slots;
    if(indirect) {
        const auto pointer=aligned_slot(get(payload,"sret_pointer_offset"),8,8,frame);
        slots.emplace_back(pointer,pointer+8);
        e.line("mov "+mem(8,"rbp",pointer)+", rdi");
    }
    for(size_t i=0;i<rows.size();++i) {
        const auto size=plan_number(rows[i],"size");
        const auto dest=aligned_slot(get(values[i],"frame_offset"),size,
                                     plan_number(rows[i],"alignment"),frame);
        slots.emplace_back(dest,dest+static_cast<long long>(size));
        const auto *loc=get(rows[i],"location");
        if(kind(loc,MLVM_K_STRING))store_piece(e,text(loc),dest,size);
        else if(get(loc,"pieces"))for_pieces(loc,dest,[&](auto r,auto o,auto n){store_piece(e,r,o,n);});
    }
    std::sort(slots.begin(),slots.end());
    for(size_t i=1;i<slots.size();++i)
        if(slots[i].first<slots[i-1].second)
            throw std::invalid_argument("AMD64 ABI incoming frame slots overlap");
    // After push rbp/mov rbp,rsp, the first incoming stack argument is at
    // rbp+16 (saved rbp and the return address account for two words).
    for(size_t i=0;i<rows.size();++i) {
        const auto *loc=get(rows[i],"location");
        if(get(loc,"stack_offset")) {
            const auto size=plan_number(rows[i],"size");
            const auto dest=aligned_slot(get(values[i],"frame_offset"),size,
                                         plan_number(rows[i],"alignment"),frame);
            copy(e,"rbp",dest,"rbp",16+static_cast<long long>(plan_number(loc,"stack_offset")),size);
        }
    }
    put(plan.get(),"instructions",std::move(e.lines));
    put(plan.get(),"requires_frame_pointer",boolean(true));
    return plan;
}
inline Value lower_call(const mlvm_k_value *payload) {
    const auto frame=frame_size(payload);
    auto plan=assign(payload);
    auto *args=get(payload,"args");if(!args)args=get(payload,"arguments");
    auto target=text(get(payload,"target"));if(target.empty())target=text(get(payload,"callee"));
    if(!symbol(target))throw std::invalid_argument("AMD64 ABI requires a direct symbol callee");
    const auto *ret=get(plan.get(),"return_location");
    const auto return_kind=text(get(ret,"kind"));
    const auto ret_size=return_kind=="void"?0:plan_number(ret,"size");
    const bool indirect=return_kind=="indirect";
    long long dest=0;
    if(ret_size)dest=aligned_slot(get(payload,"result_offset"),ret_size,
                                  plan_number(ret,"alignment"),frame);
    const auto allocation=plan_number(plan.get(),"stack_allocation");
    Emitter e;
    if(allocation)e.line("sub rsp, "+std::to_string(allocation));
    const auto rows=items(get(plan.get(),"arguments"));
    const auto values=items(args);
    // Materialize stack arguments first: scratch registers never overlap
    // assigned GPRs or vector argument registers.
    for(size_t i=0;i<rows.size();++i) {
        const auto size=plan_number(rows[i],"size");
        const auto source=aligned_slot(get(values[i],"frame_offset"),size,
                                       plan_number(rows[i],"alignment"),frame);
        const auto *loc=get(rows[i],"location");
        if(get(loc,"stack_offset"))
            copy(e,"rsp",static_cast<long long>(plan_number(loc,"stack_offset")),"rbp",source,size);
    }
    if(indirect)e.line("lea rdi, "+addr("rbp",dest));
    for(size_t i=0;i<rows.size();++i) {
        const auto size=plan_number(rows[i],"size");
        const auto source=aligned_slot(get(values[i],"frame_offset"),size,
                                       plan_number(rows[i],"alignment"),frame);
        const auto *loc=get(rows[i],"location");
        if(kind(loc,MLVM_K_STRING))load_piece(e,text(loc),source,size);
        else if(get(loc,"pieces"))for_pieces(loc,source,[&](auto r,auto o,auto n){load_piece(e,r,o,n);});
    }
    if(flag(get(plan.get(),"variadic"),"variadic"))e.line("mov eax, "+std::to_string(plan_number(plan.get(),"al")));
    e.line("call "+std::string(target));
    if(allocation)e.line("add rsp, "+std::to_string(allocation));
    if(return_kind=="registers")
        for_pieces(ret,dest,[&](auto r,auto o,auto n){store_piece(e,r,o,n);});
    put(plan.get(),"instructions",std::move(e.lines));
    put(plan.get(),"requires_frame_pointer",boolean(true));
    return plan;
}
inline Value lower_return(const mlvm_k_value *payload) {
    const auto frame=frame_size(payload);
    size_t budget=max_nodes;bool sret=false;
    const auto *desc=get(payload,"return_type");
    if(!desc)throw std::invalid_argument("AMD64 ABI lower_return requires return_type");
    auto ret=return_location(desc,budget,sret);
    auto r=object();Emitter e;
    const auto ret_kind=text(get(ret.get(),"kind"));
    if(ret_kind!="void") {
        const auto n=plan_number(ret.get(),"size");
        const auto source=aligned_slot(get(payload,"frame_offset"),n,
                                       plan_number(ret.get(),"alignment"),frame);
        if(sret) {
            const auto pointer=aligned_slot(get(payload,"sret_pointer_offset"),8,8,frame);
            e.line("mov r11, "+mem(8,"rbp",pointer));
            copy(e,"r11",0,"rbp",source,n);
            e.line("mov rax, r11");
        } else for_pieces(ret.get(),source,[&](auto reg,auto off,auto size){load_piece(e,reg,off,size);});
    }
    put(r.get(),"return_location",std::move(ret));put(r.get(),"instructions",std::move(e.lines));
    put(r.get(),"requires_epilogue",boolean(true));return r;
}
} // namespace mlvm::bekern::detail::amd64_sysv
#endif
