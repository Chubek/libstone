#include <edir/EDIR.hpp>
#if HAVE_EDIR_VERIFY
#include <edir/verify.hpp>
#endif
#if HAVE_EDIR_ADAPTERS
#include <edir/adapters.hpp>
#endif
#include <array>
#include <iostream>
int main(int argc,char** argv){
    using namespace edir;
    Codec c(reference_profile("rv64-mini"));
    const std::array<std::uint64_t,3> values{1,2,3};
    auto encoded=c.encode("rv64.add",values);
    if(!encoded||encoded.bytes!=Bytes{0xb3,0,0x31,0})return 1;
    auto d=c.decode(encoded.bytes);if(!d||!c.encode_exact(d))return 2;
    StreamDecoder stream(c,32);
    if(stream.feed(encoded.bytes)!=Status::ok)return 5;
    auto observed=stream.peek();
    if(!observed.result()||stream.consume(observed)!=Status::ok||stream.offset()!=4)return 5;
    const std::array<Binding,3> bindings{uint64_t(1),uint64_t(2),Symbol{"loop",0}};
    auto symbolic=c.encode_symbolic("rv64.beq",bindings);
    auto relocated=resolve_fixups(c,symbolic,0x1000,SymbolTable{{"loop",0x1008}});
    if(!relocated||!relocated.fixups.empty())return 6;
    auto branch=c.decode(relocated.bytes);
    if(!branch||branch.operands.size()!=3||branch.operands[2]!=8)return 6;
#if HAVE_EDIR_VERIFY
    if(verify_form(c,"rv64.c.nop").verdict!=Verdict::verified)return 3;
#endif
#if HAVE_EDIR_ADAPTERS
    if(argc>1){
        auto imported=adapters::import_archml(argv[1]);
        if(!validate(imported.profile).ok()||imported.codec_count()==0)return 4;
        std::cout<<"imported "<<imported.codec_count()<<" codec forms\n";
    }
#else
    (void)argc;(void)argv;
#endif
    std::cout<<"installed EDIR C++ consumer passed\n";
}
