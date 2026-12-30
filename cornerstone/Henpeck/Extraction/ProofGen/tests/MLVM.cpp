#include "../Targets/MLVM.hpp"
#include <cassert>
#include <iostream>
#if defined(__linux__) && defined(__x86_64__)
#include <sys/mman.h>
#include <cstring>
#endif
using namespace Henpeck::proofgen;
static Program sample() {
    auto w=bv64_type();auto x=variable("x",w),y=variable("y",w);
    auto mul=primitive("mul",w,{x,number(Integer(3),w)});
    auto call=Expr{Op::Call,w,"triple",{y}};
    auto sub=primitive("sub",w,{call,x});
    auto not_=primitive("bitnot",w,{sub});
    auto shift=primitive("shr",w,{not_,number(Integer(7),w)});
    auto body=primitive("xor",w,{shift,number((Integer(1)<<64)-Integer(1),w)});
    return {{},{{"triple",{{"x",w}},w,mul},{"public_entry",{{"x",w},{"y",w}},w,body}},"public_entry"};
}
int main() {
    auto program=sample();
    auto ir=emit_mlvm(program);
    assert(replay_mlvm(program,ir));
    assert(ir.find("\"value\":-1")!=std::string::npos);
    assert(ir.find("\"op\":\"shr\"")!=std::string::npos);
    assert(!replay_mlvm(program,ir+" "));
    auto native=emit_native(program);
    assert(!native.code.empty()&&replay_native(program,native));
    auto invalid=native;invalid.code.push_back('\0');assert(!replay_native(program,invalid));
    invalid=native;invalid.evidence.back()^=1;assert(!replay_native(program,invalid));
    // A forged matching byte field still fails independent decoding/replay.
    auto evidence=word_target::x86::deserialize(native.evidence);
    evidence.code.push_back(0);
    invalid={std::string(evidence.code.begin(),evidence.code.end()),word_target::x86::serialize(evidence)};
    assert(!replay_native(program,invalid));
#if defined(__linux__) && defined(__x86_64__)
    // Execute only the artifact produced and replayed above (never rejected bytes).
    auto code=mmap(nullptr,native.code.size(),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(code!=MAP_FAILED);
    std::memcpy(code,native.code.data(),native.code.size());
    assert(mprotect(code,native.code.size(),PROT_READ|PROT_EXEC)==0);
    using Fn=std::uint64_t(*)(std::uint64_t,std::uint64_t);
    auto fn=reinterpret_cast<Fn>(code);
    std::uint64_t x=1,y=5;
    for(unsigned i=0;i<4096;++i) {
        x=x*6364136223846793005ULL+1;y=y*1442695040888963407ULL+13;
        assert(fn(x,y)==((~(y*3-x)>>7)^UINT64_MAX));
    }
    assert(munmap(code,native.code.size())==0);
#endif
    auto changed=program;changed.functions.back().body.kids[1]=number(Integer(0),bv64_type());
    assert(!replay_native(changed,native));assert(!replay_mlvm(changed,ir));
    auto w=bv64_type();
    Program many{{},{{"main",{},w,number(Integer(1),w)}},"main"};
    for(int i=0;i<7;++i)many.functions[0].params.push_back({"x"+std::to_string(i),w});
    assert(replay_mlvm(many,emit_mlvm(many)));
    bool rejected=false;try{(void)emit_native(many);}catch(const Error&){rejected=true;}assert(rejected);
    Program shifts{{},{{"main",{{"x",w},{"n",w}},w,primitive("shl",w,{variable("x",w),variable("n",w)})}},"main"};
    rejected=false;try{(void)emit_mlvm(shifts);}catch(const Error&){rejected=true;}assert(rejected);
    shifts.functions[0].body.kids[1]=number(Integer(64),w);
    rejected=false;try{(void)emit_native(shifts);}catch(const Error&){rejected=true;}assert(rejected);
    Program nat{{},{{"main",{},nat_type(),number(Integer(0))}},"main"};
    rejected=false;try{(void)emit_native(nat);}catch(const Error&){rejected=true;}assert(rejected);
#ifdef HENPECK_PROOFGEN_WITH_MLVM
    assert(mlvm_linked_verifier_available());
    // Direct call into real ILKERN: an undefined return use is rejected.
    auto malformed=word_target::SSA(word_target::Lower(program,{}).run(),{}).take();
    malformed.result="undefined_ssa_name";
    rejected=false;try{word_target::linked_verify(malformed);}catch(const Error&){rejected=true;}
    assert(rejected);
#else
    assert(!mlvm_linked_verifier_available());
#endif
    std::cout<<"MLVM/native target replay passed\n";
}
