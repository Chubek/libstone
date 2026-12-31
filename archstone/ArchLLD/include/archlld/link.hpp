#pragma once
#include <archbfo/relocation.hpp>
#include <string>
#include <functional>
#include <optional>
#include <vector>

namespace archlld {
using archbfo::Bytes;
using archbfo::U;
using archbfo::I;

struct Input {
    std::string name;
    Bytes bytes;
};
struct LinkOptions {
    std::string entry="_start";
    U base=0x400000;
    bool gc_sections=false;
    bool relocatable=false;
    archbfo::Limits limits{};
    std::map<std::string,U,std::less<>> section_alignment; // name -> minimum alignment
    std::vector<std::string> retain_sections;
    std::vector<std::string> section_order; // preferred names, stable ties within permission groups
    bool preserve_debug=true;
};
struct Segment {
    U address=0, offset=0, file_size=0, memory_size=0;
    unsigned flags=0; // ELF PF_R/PF_W/PF_X
    U alignment=4096, prior_end=0;
};
struct SectionPlacement {
    std::string input, name;
    U index=0, address=0, offset=0, size=0, alignment=1;
    unsigned flags=0;
};
struct ResolvedSymbol {
    std::string name, input;
    U address=0, size=0;
    unsigned binding=0;
    bool absolute=false, common=false;
};
struct RelocationRecord {
    std::string input, symbol;
    U section=0, offset=0, type=0, address=0, symbol_address=0, value=0;
    I addend=0;
    unsigned width=0; // bytes
    unsigned bits=0;
    bool pc_relative=false, is_signed=false;
};
struct Dependency {
    std::string input, provider, symbol;
};
struct LinkCache {
    // Trusted local cache of immutable records keyed by the exact input,
    // descriptor, limits, and resolved fragment content.
    std::function<std::optional<Bytes>(std::string_view)> load;
    std::function<void(std::string_view,const Bytes&)> save;
};
struct IncrementalStats {
    std::size_t parsed_hits=0,parsed_misses=0,fragment_hits=0,fragment_misses=0;
    std::size_t input_hits=0,input_misses=0;
};
struct LinkResult {
    Bytes image;
    U entry=0;
    std::vector<Segment> segments;
    std::vector<SectionPlacement> sections;
    std::vector<SectionPlacement> discarded_sections;
    std::vector<ResolvedSymbol> symbols;
    std::vector<RelocationRecord> relocations;
    std::vector<std::string> inputs;
    std::vector<Dependency> dependencies;
    IncrementalStats cache;
};
LinkResult link(const archbfo::Registry&,const std::vector<Input>&,const LinkOptions& options={});
LinkResult incremental_link(const archbfo::Registry&,const std::vector<Input>&,const LinkOptions&,const LinkCache&);
}
