#pragma once
#include <capsule/capsule.hpp>
namespace capsule::reference {
// Tiny, target-neutral expression compiler: u8/u32, at most eight inputs,
// constants and modular add/sub/mul. No memory, exceptions, FP, or FFI.
Bytes canonicalize(std::string_view source);
std::uint32_t evaluate(std::string_view ir,const std::vector<std::uint32_t>& inputs);
// The fold profile simplifies constants and chains of constant add/sub offsets.
// The retain profile returns the original canonical IR.
Bytes fold(Context&,std::string_view ir);
Validation validate(Context&,std::string_view reference,std::string_view candidate);
struct Options {
    std::uint64_t revision=1, seed=1, profile_epoch=1;
    std::string profile="fold";
    Reproducibility reproducibility=Reproducibility::Bytes;
    bool allow_bounded=false;
};
// Executable identity is an actual content-addressed compiler artifact provided
// by the host. It must match when replaying. No capsule-selected code executes.
Registry registry(Store&,const Digest& executable);
Recipe recipe(Store&,std::string_view source,const Digest& executable,Options={});
}
