#include <shiba30/frontend_providers.hpp>
#include <shiba30_features.h>
#include <shiba30_policy.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <vector>

using context = std::unique_ptr<sh_context,decltype(&sh_free)>;
static void check(bool result) { if (!result) std::abort(); }

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* bytes, size_t size) {
    // All engines are deprived of script, native library, external process,
    // and filesystem include permission. The harness is still ordinary trusted
    // test code, not an isolation boundary.
    if (size>4096) return 0;
    auto policy=sh_restricted_policy();
    policy.input_bytes=4096;policy.tree_nodes=512;policy.output_bytes=65536;
    if (sh_has_capability("language.c23")) {
        context c(sh_new(),sh_free);check(bool(c));
        check(sh_set_policy(c.get(),&policy)==1);
        // Exercise both expression/type analysis and parser-only contracts.
        if (size && (bytes[0]&1)) check(sh_set_semantic_analysis(c.get(),1)==1);
        if (sh_parse_c(c.get(),bytes,size,"fuzz.c")) {
            check(sh_root(c.get(),SH_AST)!=SH_NONE);
            check(sh_validate(c.get())==1);
        }
    }
    {
        static auto install=shiba30::frontend::tria_parser(
            "fuzz.words", "root = word (' ' word)*; word = [a-z]+;", "root");
        context c(sh_new_core(),sh_free);check(bool(c));
        check(sh_set_policy(c.get(),&policy)==1);
        check(install(c.get())==1);
        if (sh_compile(c.get(),bytes,size,"fuzz.words",nullptr)) {
            check(sh_root(c.get(),SH_AST)!=SH_NONE);
            check(sh_validate(c.get())==1);
        }
    }
    return 0;
}
#ifdef SHIBA30_FUZZ_SMOKE_MAIN
int main() {
    constexpr std::array seeds{
        std::string_view("int f(void){return 1;}"), std::string_view("struct S { int x; int x; };"),
        std::string_view("alpha beta gamma"), std::string_view("int x = ;"),
        std::string_view("(((())))"), std::string_view("a"), std::string_view("")
    };
    for (auto seed:seeds)
        LLVMFuzzerTestOneInput(reinterpret_cast<const uint8_t*>(seed.data()),seed.size());
    uint32_t state=0x9e3779b9u;
    auto next=[&](){state^=state<<13;state^=state>>17;state^=state<<5;return state;};
    for (unsigned i=0;i<256;++i) {
        std::vector<uint8_t> data(next()%256);
        for (auto& ch:data) ch=static_cast<uint8_t>(next()&255);
        LLVMFuzzerTestOneInput(data.data(),data.size());
    }
}
#endif
