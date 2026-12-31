#pragma once
#include <archlld/loader.hpp>
namespace archlld::loader {
struct ElfExport { std::string name; Address address{},size{}; bool weak=false; };
struct ElfTLS { Address address{},size{},alignment{}; Bytes initial; };
struct ElfPrepared {
    Image image;
    std::vector<ElfExport> exports;
    std::optional<ElfTLS> tls;
    std::vector<Address> initializers,finalizers;
};
// Prepare a guest ELF shared object: checked native-word relocation, eager
// symbol lookup and initialization/TLS metadata. No code is run. The empty
// module name in resolver calls denotes the caller's ELF global lookup scope.
ElfPrepared prepare_elf(const archbfo::Object&,Address base,const GuestResolver&);
}
