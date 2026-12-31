#pragma once
#include <archlld/loader.hpp>

namespace archlld::loader {
struct MachOExport {
    std::string name;
    Address address{},rva{},flags{};
    std::string reexport_module,reexport_name;
    bool absolute=false;
};
// Addresses are preferred guest virtual addresses (absolute symbols are
// unshifted); reexports carry explicit dependency/name metadata.
std::vector<MachOExport> macho_exports(const archbfo::Object&);
// Classic dyld-info and non-authenticated 64/64_OFFSET chained fixups;
// eager binding into a managed guest image. No native execution or dyld calls.
Image prepare_macho(const archbfo::Object&,Address base,const GuestResolver&);
}
