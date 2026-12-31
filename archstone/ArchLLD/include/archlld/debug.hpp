#pragma once
#include <archlld/link.hpp>
#include <optional>
#include <span>
namespace archlld {
struct DebugUnit {
    std::string section;
    std::uint64_t offset=0,length=0,abbrev_offset=0;
    std::uint16_t version=0;
    std::uint8_t address_size=0;
};
struct SourceRange {
    std::uint64_t begin=0,end=0,line=0,column=0,discriminator=0;
    std::string file,directory;
    bool statement=false;
};
struct DebugReport {
    std::vector<DebugUnit> units;
    std::vector<SourceRange> lines; // half-open ranges, in DWARF sequence order
};
bool debug_available() noexcept;
// Yellowstone qdwarf inspection of a linked uncompressed debug image. ELF
// ET_REL inputs are rejected even if they have no remaining relocations.
// Throws on malformed/unsupported data or when the provider is disabled.
DebugReport inspect_debug(std::span<const std::uint8_t> image);
std::optional<SourceRange> lookup_source(const DebugReport&,std::uint64_t address);
// Internal/native provider bridge. Objects must be selected inputs (including
// selected archive members), with stable unique identities matching placements.
struct DebugObject {std::string name;const archbfo::Object* object=nullptr;};
void preserve_debug(const archbfo::Registry&,const std::vector<DebugObject>&,LinkResult&,const LinkOptions&);
}
