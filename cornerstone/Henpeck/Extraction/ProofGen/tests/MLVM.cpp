#include "../Targets/MLVM.hpp"
#include "../../../Tests/NativeCall.hpp"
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
template<class Check>
static void rejects(Check check) {
    bool rejected=false;
    try {check();}catch(const Error&){rejected=true;}
    assert(rejected);
}
#if defined(__linux__) && defined(__x86_64__)
template<class Fn,class Check>
static void execute_native(const Program& program,Check check) {
    const auto artifact=emit_native(program);
    assert(replay_native(program,artifact));
    auto code=mmap(nullptr,artifact.code.size(),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    assert(code!=MAP_FAILED);
    std::memcpy(code,artifact.code.data(),artifact.code.size());
    assert(mprotect(code,artifact.code.size(),PROT_READ|PROT_EXEC)==0);
    check(reinterpret_cast<Fn>(code));
    assert(munmap(code,artifact.code.size())==0);
}
#endif
int main() {
    auto program=sample();
    auto ir=emit_mlvm(program);
    assert(replay_mlvm(program,ir));
    assert(ir.find("\"value\":-1")!=std::string::npos);
    assert(ir.find("\"op\":\"shr\"")!=std::string::npos);
    assert(!replay_mlvm(program,ir+" "));
    const auto source=word_target::Lower(program,{}).run();
    const auto parsed=word_target::WordJson(ir,{}).parse();
    assert(word_target::decode(parsed,source,{})==source.body);
    auto malformed=parsed;
    for(auto& ins:malformed.instructions)if(ins.op=="mul")ins.op="add";
    const auto wrong_operation=word_target::json(malformed,{});
    rejects([&]{word_target::validate_json(wrong_operation,source,{});});
    malformed=parsed;
    for(auto& ins:malformed.instructions)if(ins.op=="and")ins.op="or";
    const auto unmasked=word_target::json(malformed,{});
    rejects([&]{word_target::validate_json(unmasked,source,{});});
    malformed=parsed;
    malformed.instructions.back().result=malformed.instructions.front().result;
    rejects([&]{word_target::validate_json(word_target::json(malformed,{}),source,{});});
    auto oversized_integer=ir;
    oversized_integer.replace(oversized_integer.find("\"value\":-1")+8,2,"9223372036854775808");
    rejects([&]{word_target::validate_json(oversized_integer,source,{});});
    auto short_limit=Limits{};short_limit.bytes=ir.size()-1;
    assert(!replay_mlvm(program,ir,short_limit));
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
    using Fn=std::uint64_t(*)(std::uint64_t,std::uint64_t);
    execute_native<Fn>(program,[&](Fn fn){
        std::uint64_t x=1,y=5;
        auto w=bv64_type();
        for(unsigned i=0;i<4096;++i) {
            x=x*6364136223846793005ULL+1;y=y*1442695040888963407ULL+13;
            auto result=Henpeck::tests::call_word_code(fn,x,y);
            assert(result==((~(y*3-x)>>7)^UINT64_MAX));
            if(i<64)assert(result==word(evaluate(program,{numeric_value(word_integer(x),w),
                                                         numeric_value(word_integer(y),w)}).number));
        }
    });
#endif
    auto changed=program;changed.functions.back().body.kids[1]=number(Integer(0),bv64_type());
    assert(!replay_native(changed,native));assert(!replay_mlvm(changed,ir));
    const auto different_native=emit_native(changed);
    auto other_bytes=word_target::x86::deserialize(different_native.evidence).code;
    auto rebound=word_target::x86::deserialize(native.evidence);
    rebound.code=std::move(other_bytes);
    invalid={different_native.code,word_target::x86::serialize(rebound)};
    assert(!replay_native(program,invalid));
    assert(!replay_native(program,different_native));
    auto w=bv64_type();
    auto x=variable("x",w);
    for(auto count:{0,1,63}) {
        Program edge{{},{{"main",{{"x",w}},w,primitive("shr",w,{x,number(Integer(count),w)})}},"main"};
        assert(replay_mlvm(edge,emit_mlvm(edge)));
    }
    Program signed_min{{},{{"main",{},w,number(Integer(1)<<63,w)}},"main"};
    auto minimum=emit_mlvm(signed_min);
    assert(minimum.find("\"value\":-9223372036854775808")!=std::string::npos);
    assert(replay_mlvm(signed_min,minimum));
#if defined(__linux__) && defined(__x86_64__)
    auto a=variable("a",w),b=variable("b",w),c=variable("c",w),
         d=variable("d",w),e=variable("e",w),f=variable("f",w);
    auto high=primitive("shl",w,{primitive("add",w,{a,b}),number(Integer(63),w)});
    auto low=primitive("shr",w,{primitive("bitand",w,{c,d}),number(Integer(1),w)});
    auto tail=primitive("neg",w,{primitive("sub",w,{e,f})});
    auto body=primitive("bitor",w,{primitive("xor",w,{high,low}),tail});
    Program six{{},{{"main",{{"a",w},{"b",w},{"c",w},{"d",w},{"e",w},{"f",w}},w,body}},"main"};
    using Six=std::uint64_t(*)(std::uint64_t,std::uint64_t,std::uint64_t,std::uint64_t,std::uint64_t,std::uint64_t);
    execute_native<Six>(six,[](Six fn){
        std::uint64_t key=9;
        auto step=[&]{key=key*UINT64_C(2862933555777941757)+3037000493;return key;};
        for(unsigned i=0;i<512;++i) {
            const auto a=step(),b=step(),c=step(),d=step(),e=step(),f=step();
            assert(Henpeck::tests::call_word_code(fn,a,b,c,d,e,f)==((((a+b)<<63)^((c&d)>>1))|(f-e)));
        }
    });
#endif
    Program many{{},{{"main",{},w,number(Integer(1),w)}},"main"};
    for(int i=0;i<7;++i)many.functions[0].params.push_back({"x"+std::to_string(i),w});
    assert(replay_mlvm(many,emit_mlvm(many)));
    rejects([&]{(void)emit_native(many);});
    Program shifts{{},{{"main",{{"x",w},{"n",w}},w,primitive("shl",w,{variable("x",w),variable("n",w)})}},"main"};
    rejects([&]{(void)emit_mlvm(shifts);});
    shifts.functions[0].body.kids[1]=number(Integer(64),w);
    rejects([&]{(void)emit_native(shifts);});
    Program nat{{},{{"main",{},nat_type(),number(Integer(0))}},"main"};
    rejects([&]{(void)emit_native(nat);});
#ifdef HENPECK_PROOFGEN_WITH_MLVM
    assert(mlvm_linked_verifier_available());
    // Direct call into real ILKERN: an undefined return use is rejected.
    malformed=parsed;
    malformed.result="undefined_ssa_name";
    rejects([&]{word_target::linked_verify(malformed);});
    // The dependency's real constant folder treats shr as signed. Its
    // arithmetic result must still become the intended logical word.
    Program constant_shift{{},{{"main",{},w,primitive("shr",w,
        {number((Integer(1)<<64)-Integer(1),w),number(Integer(63),w)})}},"main"};
    auto shift_json=emit_mlvm(constant_shift);
    auto shift_module=word_target::WordJson(shift_json,{}).parse();
    auto payload=word_target::linked_input(shift_module);
    auto opts=word_target::object();
    word_target::put(opts,"operation",word_target::str("fold_constants"));
    auto folded=word_target::tree(mlvm_ilkern_run("ilkern.opt.constant_sccp",payload.get(),opts.get()));
    auto result=mlvm_k_get(folded.get(),"result");
    auto status=mlvm_k_get(result,"status");
    assert(status&&status->kind==MLVM_K_STRING&&std::string(status->as.string)=="ok");
    auto value=mlvm_k_get(result,"value");
    auto count=mlvm_k_get(value,"folded");
    assert(count&&count->kind==MLVM_K_INTEGER&&count->as.integer==2);
    auto first=[](const mlvm_k_value* array) {
        assert(array&&array->kind==MLVM_K_ARRAY&&array->as.array.len!=0);
        return array->as.array.items[0];
    };
    auto function=first(mlvm_k_get(mlvm_k_get(value,"module"),"functions"));
    auto block=first(mlvm_k_get(function,"blocks"));
    auto instructions=mlvm_k_get(block,"instructions");
    assert(instructions&&instructions->kind==MLVM_K_ARRAY);
    bool found_return=false;
    for(std::size_t i=0;i<instructions->as.array.len;++i) {
        auto ins=instructions->as.array.items[i];
        auto name=mlvm_k_get(ins,"result");
        assert(name&&name->kind==MLVM_K_STRING);
        if(shift_module.result!=name->as.string)continue;
        auto immediate=mlvm_k_get(ins,"value");
        assert(immediate&&immediate->kind==MLVM_K_INTEGER&&immediate->as.integer==1);
        found_return=true;
    }
    assert(found_return);
#else
    assert(!mlvm_linked_verifier_available());
#endif
    std::cout<<"MLVM/native target replay passed\n";
}
