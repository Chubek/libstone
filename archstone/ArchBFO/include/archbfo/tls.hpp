#pragma once
#include "core.hpp"

namespace archbfo {

// Stable values exported as the ELF tls_reloc attribute. They describe the
// relocation's ABI use, not the final access model chosen by the linker.
enum class ElfTlsReloc : U {
    none, local_exec, initial_exec, general_dynamic, local_dynamic,
    descriptor_reference, descriptor_call, descriptor_dynamic,
    module_id, dtp_offset, tp_offset, descriptor_marker, model_marker
};

inline U elf_tls_reloc(U machine, U type) {
    using Kind = ElfTlsReloc;
    struct Range { U first, last; Kind kind; };
    static constexpr Range i386[] = {
        {14,14,Kind::tp_offset}, {15,16,Kind::initial_exec},
        {17,17,Kind::local_exec}, {18,18,Kind::general_dynamic},
        {19,19,Kind::local_dynamic}, {24,27,Kind::general_dynamic},
        {28,31,Kind::local_dynamic}, {32,32,Kind::dtp_offset},
        {33,33,Kind::initial_exec}, {34,34,Kind::local_exec},
        {35,35,Kind::module_id}, {36,36,Kind::dtp_offset},
        {37,37,Kind::tp_offset}, {39,39,Kind::descriptor_reference},
        {40,40,Kind::descriptor_call}, {41,41,Kind::descriptor_dynamic},
    };
    static constexpr Range x86_64[] = {
        {16,16,Kind::module_id}, {17,17,Kind::dtp_offset}, {18,18,Kind::tp_offset},
        {19,19,Kind::general_dynamic}, {20,20,Kind::local_dynamic},
        {21,21,Kind::dtp_offset}, {22,22,Kind::initial_exec}, {23,23,Kind::local_exec},
        {34,34,Kind::descriptor_reference}, {35,35,Kind::descriptor_call},
        {36,36,Kind::descriptor_dynamic},
    };
    static constexpr Range arm[] = {
        {13,13,Kind::descriptor_dynamic}, {17,17,Kind::module_id},
        {18,18,Kind::dtp_offset}, {19,19,Kind::tp_offset},
        {90,90,Kind::descriptor_reference}, {91,91,Kind::descriptor_call},
        {92,92,Kind::descriptor_marker}, {93,93,Kind::descriptor_call},
        {104,104,Kind::general_dynamic}, {105,105,Kind::local_dynamic},
        {106,106,Kind::dtp_offset}, {107,107,Kind::initial_exec},
        {108,108,Kind::local_exec}, {109,109,Kind::dtp_offset},
        {110,110,Kind::local_exec}, {111,111,Kind::initial_exec},
        {129,130,Kind::descriptor_marker},
    };
    static constexpr Range aarch64[] = {
        {512,516,Kind::general_dynamic}, {517,522,Kind::local_dynamic},
        {523,538,Kind::dtp_offset}, {539,543,Kind::initial_exec},
        {544,559,Kind::local_exec}, {560,566,Kind::descriptor_reference},
        {567,568,Kind::descriptor_marker}, {569,569,Kind::descriptor_call},
        {570,571,Kind::local_exec}, {572,573,Kind::dtp_offset},
        {1028,1028,Kind::module_id}, {1029,1029,Kind::dtp_offset},
        {1030,1030,Kind::tp_offset}, {1031,1031,Kind::descriptor_dynamic},
    };
    static constexpr Range riscv[] = {
        {6,7,Kind::module_id}, {8,9,Kind::dtp_offset}, {10,11,Kind::tp_offset},
        {12,12,Kind::descriptor_dynamic}, {21,21,Kind::initial_exec},
        {22,22,Kind::general_dynamic}, {29,32,Kind::local_exec},
        {49,50,Kind::local_exec}, {62,64,Kind::descriptor_reference},
        {65,65,Kind::descriptor_call},
    };
    static constexpr Range loongarch[] = {
        {6,7,Kind::module_id}, {8,9,Kind::dtp_offset}, {10,11,Kind::tp_offset},
        {13,14,Kind::descriptor_dynamic}, {83,86,Kind::local_exec},
        {87,94,Kind::initial_exec}, {95,96,Kind::local_dynamic},
        {97,98,Kind::general_dynamic}, {111,118,Kind::descriptor_reference},
        {119,119,Kind::descriptor_marker}, {120,120,Kind::descriptor_call},
        {121,123,Kind::local_exec}, {124,124,Kind::local_dynamic},
        {125,125,Kind::general_dynamic}, {126,126,Kind::descriptor_reference},
    };
    static constexpr Range powerpc[] = {
        {67,67,Kind::model_marker}, {68,68,Kind::module_id},
        {69,72,Kind::local_exec}, {73,73,Kind::tp_offset},
        {74,78,Kind::dtp_offset}, {79,82,Kind::general_dynamic},
        {83,86,Kind::local_dynamic}, {87,90,Kind::initial_exec},
        {91,94,Kind::dtp_offset},
    };
    static constexpr Range powerpc32[] = {
        {95,95,Kind::general_dynamic}, {96,96,Kind::local_dynamic},
    };
    static constexpr Range powerpc64[] = {
        {95,100,Kind::local_exec}, {101,106,Kind::dtp_offset},
        {107,107,Kind::general_dynamic}, {108,108,Kind::local_dynamic},
        {112,113,Kind::local_exec}, {114,115,Kind::dtp_offset},
        {146,146,Kind::local_exec}, {147,147,Kind::dtp_offset},
        {148,148,Kind::general_dynamic}, {149,149,Kind::local_dynamic},
    };
    static constexpr Range s390[] = {
        {37,37,Kind::model_marker}, {38,38,Kind::general_dynamic},
        {39,39,Kind::local_dynamic}, {40,41,Kind::general_dynamic},
        {42,44,Kind::initial_exec}, {45,46,Kind::local_dynamic},
        {47,49,Kind::initial_exec}, {50,51,Kind::local_exec},
        {52,53,Kind::dtp_offset}, {54,54,Kind::module_id},
        {55,55,Kind::dtp_offset}, {56,56,Kind::tp_offset},
        {60,60,Kind::initial_exec},
    };
    static constexpr Range sparc[] = {
        {56,59,Kind::general_dynamic}, {60,63,Kind::local_dynamic},
        {64,66,Kind::dtp_offset}, {67,71,Kind::initial_exec},
        {72,73,Kind::local_exec}, {74,75,Kind::module_id},
        {76,77,Kind::dtp_offset}, {78,79,Kind::tp_offset},
    };
    static constexpr Range mips[] = {
        {38,38,Kind::module_id}, {39,39,Kind::dtp_offset},
        {40,40,Kind::module_id}, {41,41,Kind::dtp_offset},
        {42,42,Kind::general_dynamic}, {43,43,Kind::local_dynamic},
        {44,45,Kind::dtp_offset}, {46,46,Kind::initial_exec},
        {47,48,Kind::tp_offset}, {49,50,Kind::local_exec},
    };
    auto classify = [type](std::span<const Range> ranges) -> U {
        for (const auto& range : ranges)
            if (type >= range.first && type <= range.last)
                return static_cast<U>(range.kind);
        return 0;
    };
    std::span<const Range> ranges;
    switch (machine) {
    case 2: case 18: case 43: ranges = sparc; break;
    case 3: ranges = i386; break;
    case 8: ranges = mips; break;
    case 20: case 21:
        if (type <= 94) return classify(powerpc);
        return machine == 20 ? classify(powerpc32) : classify(powerpc64);
    case 22: ranges = s390; break;
    case 40: ranges = arm; break;
    case 62: ranges = x86_64; break;
    case 183: ranges = aarch64; break;
    case 243: ranges = riscv; break;
    case 258: ranges = loongarch; break;
    }
    return classify(ranges);
}

}
