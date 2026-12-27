#include <edir/EDIR.hpp>
#include <cassert>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace edir;
namespace {
void require(bool ok,const std::string& msg){if(!ok)throw std::runtime_error(msg);}
std::uint64_t neg(int v){return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));}
void golden(const Codec& c,std::string_view form,std::vector<std::uint64_t> inputs,Bytes expected){
    auto encoded=c.encode(form,inputs);
    require(bool(encoded),std::string(form)+": "+encoded.message);
    require(encoded.bytes==expected,std::string(form)+": encoded bytes differ");
    auto decoded=c.decode(expected);
    require(bool(decoded)&&decoded.form_id==form&&decoded.operands==inputs&&decoded.consumed==expected.size(),std::string(form)+": decode mismatch: "+decoded.message);
    auto again=c.encode_exact(decoded);require(bool(again)&&again.bytes==expected,std::string(form)+": exact encoding mismatch");
    for(std::size_t n=0;n<expected.size();++n){
        auto prefix=c.decode(std::span<const uint8_t>(expected).first(n));
        require(prefix.status==Status::need_more,std::string(form)+": truncated instruction not recognized");
    }
}
}
int main(){
    for(const auto& name:reference_profiles()){
        const auto p=reference_profile(name);
        const auto validation=validate(p);
        if(!validation.ok()){
            for(const auto& d:validation.diagnostics)std::cerr<<name<<": "<<d.code<<": "<<d.subject<<": "<<d.message<<"\n";
            return 1;
        }
        assert(from_json(to_json(p))==p);
        assert(from_binary(to_binary(p))==p);
#ifdef EDIR_REFERENCE_PROFILE_DIR
        assert(load_profile(std::filesystem::path(EDIR_REFERENCE_PROFILE_DIR)/(name+".edir.json"))==p);
#endif
    }
    Codec rv(reference_profile("rv64-mini"));
    golden(rv,"rv64.add",{1,2,3},{0xb3,0x00,0x31,0x00});
    golden(rv,"rv64.sub",{1,2,3},{0xb3,0x00,0x31,0x40});
    golden(rv,"rv64.addi",{1,2,neg(-16)},{0x93,0x00,0x01,0xff});
    golden(rv,"rv64.beq",{1,2,neg(-4)},{0xe3,0x8e,0x20,0xfe});
    golden(rv,"rv64.c.addi",{1,1},{0x85,0x00});
    golden(rv,"rv64.c.nop",{},{0x01,0x00});
    require(!rv.encode("rv64.beq",std::vector<uint64_t>{1,2,3}),"unaligned branch displacement");
    Codec no_compressed(reference_profile("rv64-mini"),Context{"rv64",{"i"},false});
    require(!no_compressed.encode("rv64.c.nop",{}),"C disabled");
    auto unsupported=no_compressed.decode(Bytes{1,0});require(unsupported.status==Status::unsupported&&unsupported.consumed==0,"disabled instruction was decoded");
    auto partial_unknown=rv.decode(Bytes{0x0b,0x00});
    require(partial_unknown.status==Status::need_more&&partial_unknown.required==4&&partial_unknown.consumed==0,
        "unknown 32-bit instruction length recognized before opcode lookup");
    require(rv.decode(Bytes{0x0b,0,0,0}).status==Status::unsupported,"full unknown 32-bit instruction");
    require(rv.decode(Bytes{0x1f,0}).status==Status::unsupported,"48-bit family recognized");
    require(rv.decode(Bytes{0x3f,0}).status==Status::unsupported,"64-bit family recognized");
    require(rv.decode(Bytes{0x7f,0}).status==Status::unsupported,"longer parcel family recognized");
    auto symbolic=rv.encode_symbolic("rv64.beq",std::vector<Binding>{uint64_t(1),uint64_t(2),Symbol{"loop",4}});
    require(bool(symbolic)&&symbolic.fixups.size()==1&&symbolic.fixups[0].kind=="R_RISCV_BRANCH"&&symbolic.fixups[0].addend==4,"branch symbolic fixup");
    auto resolved=resolve_fixups(rv,symbolic,0x1000,SymbolTable{{"loop",0x1008}});
    require(bool(resolved)&&resolved.bytes==Bytes({0x63,0x86,0x20,0})&&resolved.fixups.empty(),
        "RISC-V split relocation PC, addend and scale");
    Codec a64(reference_profile("aarch64-mini"));
    golden(a64,"a64.add.x",{1,2,3},{0x41,0x00,0x03,0x8b});
    golden(a64,"a64.b",{neg(-4)},{0xff,0xff,0xff,0x17});
    golden(a64,"a64.ret",{30},{0xc0,0x03,0x5f,0xd6});
    golden(a64,"a64.nop",{},{0x1f,0x20,0x03,0xd5});
    Codec x86(reference_profile("x86-64-mini"));
    golden(x86,"x64.add.rr",{0,3},{0x48,0x01,0xd8});
    golden(x86,"x64.add.rr",{9,10},{0x4d,0x01,0xd1});
    golden(x86,"x64.mov.ri",{9,UINT64_C(0x123456789abcdef0)},{0x49,0xb9,0xf0,0xde,0xbc,0x9a,0x78,0x56,0x34,0x12});
    golden(x86,"x64.jmp.rel8",{neg(-2)},{0xeb,0xfe});
    golden(x86,"x64.jmp.rel32",{neg(-5)},{0xe9,0xfb,0xff,0xff,0xff});
    auto canonical=x86.encode_mnemonic("jmp",std::vector<uint64_t>{200});require(bool(canonical)&&canonical.form_id=="x64.jmp.rel32","rel32 selected");
    auto j=x86.decode(Bytes{0x90,0xc3});require(bool(j)&&j.consumed==1,"stream only consumes one instruction");
    auto forged=j;forged.original[0]=0xc3;require(!x86.encode_exact(forged),"forged original bytes rejected");
    Codec wasm(reference_profile("wasm-mini"));
    golden(wasm,"wasm.i32.const",{neg(-2)},{0x41,0x7e});
    golden(wasm,"wasm.i64.const",{UINT64_C(0x8000000000000000)},{0x42,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x7f});
    golden(wasm,"wasm.local.get",{128},{0x20,0x80,0x01});
    for(const auto& item:std::vector<std::pair<Bytes,Bytes>>{
        {{0x20,0x80,0},{0x20,0}},
        {{0x41,0x83,0},{0x41,3}},
        {{0x41,0xff,0x7f},{0x41,0x7f}},
        {{0x41,0x80,0x80,0x80,0x80,0},{0x41,0}},
        {{0x20,0xff,0xff,0xff,0xff,0x0f},{0x20,0xff,0xff,0xff,0xff,0x0f}}}){
        auto decoded=wasm.decode(item.first);
        require(bool(decoded)&&decoded.consumed==item.first.size(),"Wasm legal padding");
        auto exact=wasm.encode_exact(decoded),canonical=wasm.encode(decoded.form_id,decoded.operands);
        require(bool(exact)&&exact.bytes==item.first,"exact padded Wasm roundtrip");
        require(bool(canonical)&&canonical.bytes==item.second,"canonical Wasm roundtrip");
    }
    require(!wasm.decode(Bytes{0x20,0x80,0x80,0x80,0x80,0x10}),"ULEB invalid terminal bits");
    require(!wasm.decode(Bytes{0x41,0x80,0x80,0x80,0x80,0x08}),"SLEB invalid terminal sign bits");
    auto strict_wasm=reference_profile("wasm-mini");
    for(auto& f:strict_wasm.forms)for(auto& o:f.operands)o.leb_policy=LebPolicy::canonical;
    require(!Codec(strict_wasm).decode(Bytes{0x20,0x80,0}),"canonical policy remains available");
    StreamDecoder session(wasm,32,100);
    require(session.feed(Bytes{0x41,0x83})==Status::ok,"feed partial padded immediate");
    auto incomplete=session.peek();
    require(incomplete.result().status==Status::need_more&&session.offset()==100&&
        session.consume(incomplete)==Status::need_more&&session.offset()==100,"incomplete stream stays uncommitted");
    require(session.feed(Bytes{0,0x0b})==Status::ok,"feed padded immediate completion");
    require(session.consume(incomplete)==Status::not_found,"stale peek cannot commit later input");
    auto padded=session.peek();
    require(bool(padded.result())&&padded.result().original==Bytes({0x41,0x83,0})&&
        session.consume(padded)==Status::ok&&session.offset()==103,"exact padded consume");
    auto end=session.peek();
    require(bool(end.result())&&session.consume(end)==Status::ok&&session.offset()==104,"next stream opcode");
    session.finish();require(session.peek().end_of_stream(),"clean EOF");
    StreamEncoder exact_stream(wasm,32),canonical_stream(wasm,32);
    require(bool(exact_stream.append_exact(padded.result()))&&bool(canonical_stream.append_canonical(padded.result())),
        "exact versus canonical stream output");
    require(exact_stream.take()==Bytes({0x41,0x83,0})&&canonical_stream.take()==Bytes({0x41,3}),
        "stream preserves exact padding only when requested");
    Codec bpf(reference_profile("ebpf-mini"));
    golden(bpf,"bpf.add64.x",{1,2},{0x0f,0x21,0,0,0,0,0,0});
    golden(bpf,"bpf.lddw",{1,UINT64_C(0x1122334455667788)},{0x18,0x01,0,0,0x88,0x77,0x66,0x55,0,0,0,0,0x44,0x33,0x22,0x11});
    Codec ppc(reference_profile("ppc64be-mini"));
    golden(ppc,"ppc.addi",{3,4,neg(-1)},{0x38,0x64,0xff,0xff});
    golden(ppc,"ppc.blr",{},{0x4e,0x80,0x00,0x20});
    std::cout<<"EDIR six independent reference profiles and 22 wire goldens passed\n";
}
