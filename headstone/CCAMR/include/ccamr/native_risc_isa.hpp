#pragma once
/// @file native_risc_isa.hpp
/// @implstring Internal little-endian A64 and RV64IMD instruction encoders
/// for the scalar native lowering in native_risc.hpp. Local branches are
/// resolved in process; no assembler, relaxation pass or external tool is used.
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ccamr::native_risc::detail {

enum class Condition { eq, ne, lt, ge, ult, uge };
enum class IntegerOp { add, sub, mul, bit_and, bit_or, bit_xor };
enum class FloatOp { add, sub, mul, div };
enum class FloatCompare { eq, ne, lt, le };

struct Branches {
    struct Fixup { std::size_t offset, label; };
    std::vector<std::uint32_t> words;
    std::vector<std::size_t> labels;
    std::vector<Fixup> fixups;

    void word(std::uint32_t encoding) { words.push_back(encoding); }
    std::size_t label() {
        labels.push_back(0);
        return labels.size() - 1;
    }
    void bind(std::size_t label_id) { labels[label_id] = words.size(); }
    void add_fixup(std::size_t label_id) { fixups.push_back({words.size(), label_id}); }
};

struct A64 : Branches {
    static constexpr unsigned arg(unsigned index) { return index; }
    static constexpr unsigned tmp0 = 9, tmp1 = 10, tmp2 = 11, address = 16, zero = 31;
    static constexpr unsigned ctx = 19, slots = 20, out = 21, capacity = 22, count = 23;
    static constexpr unsigned sp = 31, link = 30;

    void immediate(unsigned dst, std::uint64_t value) {
        word(0xd2800000 | (static_cast<std::uint32_t>(value & 0xffff) << 5) | dst);
        for (unsigned part = 1; part < 4; ++part) {
            const auto chunk = static_cast<std::uint32_t>((value >> (16 * part)) & 0xffff);
            if (chunk != 0) word(0xf2800000 | (part << 21) | (chunk << 5) | dst);
        }
    }
    void add_imm(unsigned dst, unsigned src, int value) {
        const auto magnitude = static_cast<unsigned>(value < 0 ? -value : value);
        word((value < 0 ? 0xd1000000 : 0x91000000) | (magnitude << 10) | (src << 5) | dst);
    }
    void move(unsigned dst, unsigned src) { add_imm(dst, src, 0); }
    void unsigned32(unsigned dst, unsigned src) { word(0x2a0003e0 | (src << 16) | dst); } // mov Wd,Ws
    void integer(IntegerOp op, unsigned dst, unsigned lhs, unsigned rhs) {
        constexpr std::uint32_t ops[] = {
            0x8b000000, 0xcb000000, 0x9b007c00, 0x8a000000, 0xaa000000, 0xca000000,
        };
        word(ops[static_cast<unsigned>(op)] | (rhs << 16) | (lhs << 5) | dst);
    }
    void memory(std::uint32_t op, unsigned reg, unsigned base, unsigned offset, unsigned scale) {
        if ((offset >> scale) >= 4096) {
            immediate(address, offset);
            integer(IntegerOp::add, address, base, address);
            base = address;
            offset = 0;
        }
        word(op | ((offset >> scale) << 10) | (base << 5) | reg);
    }
    void load(unsigned dst, unsigned base, unsigned off, bool wide = true) {
        memory(wide ? 0xf9400000 : 0xb9400000, dst, base, off, wide ? 3 : 2);
    }
    void store(unsigned src, unsigned base, unsigned off, bool wide = true) {
        memory(wide ? 0xf9000000 : 0xb9000000, src, base, off, wide ? 3 : 2);
    }
    void float_op(FloatOp op, unsigned base, unsigned dst, unsigned lhs, unsigned rhs) {
        constexpr std::uint32_t ops[] = {0x1e602800, 0x1e603800, 0x1e600800, 0x1e601800};
        memory(0xfd400000, 0, base, lhs, 3);  // ldr d0
        memory(0xfd400000, 1, base, rhs, 3);  // ldr d1
        word(ops[static_cast<unsigned>(op)] | (1u << 16));  // fop d0,d0,d1
        memory(0xfd000000, 0, base, dst, 3);  // str d0
    }
    void float_compare(FloatCompare op, unsigned dst, unsigned base, unsigned lhs, unsigned rhs) {
        // FCMP unordered sets NZCV=0011. MI/LS enforce ordered < and <=.
        constexpr unsigned inverse[] = {1, 0, 5, 8};
        memory(0xfd400000, 0, base, lhs, 3);
        memory(0xfd400000, 1, base, rhs, 3);
        word(0x1e612000);  // fcmp d0,d1
        word(0x1a9f07e0 | (inverse[static_cast<unsigned>(op)] << 12) | dst); // cset Wd
    }
    void jump(std::size_t target) {
        add_fixup(target);
        word(0x14000000);  // b imm26
    }
    void branch(Condition condition, unsigned lhs, unsigned rhs, std::size_t target) {
        constexpr unsigned inverse[] = {1, 0, 10, 11, 2, 3};
        word(0xeb00001f | (rhs << 16) | (lhs << 5));  // cmp
        word(0x54000040 | inverse[static_cast<unsigned>(condition)]); // b.!cond +8
        jump(target);
    }
    void entry_marker() { word(0xd503245f); }  // bti c (hint on older A64)
    void tail_marker() { word(0xd503249f); }  // bti j
    void jump_tail(unsigned reg) { add_imm(reg, reg, 8); word(0xd61f0000 | (reg << 5)); }
    void call(unsigned reg) { word(0xd63f0000 | (reg << 5)); }
    void ret() { word(0xd65f03c0); }
    bool resolve() {
        for (const Fixup& fix : fixups) {
            const auto delta = static_cast<std::int64_t>(labels[fix.label]) -
                               static_cast<std::int64_t>(fix.offset);
            if (delta < -0x2000000 || delta >= 0x2000000) return false;
            words[fix.offset] |= static_cast<std::uint32_t>(delta) & 0x03ffffff;
        }
        return true;
    }
};

struct RV64 : Branches {
    static constexpr unsigned arg(unsigned index) { return 10 + index; }
    static constexpr unsigned tmp0 = 5, tmp1 = 6, tmp2 = 7, address = 28, zero = 0;
    static constexpr unsigned ctx = 9, slots = 18, out = 19, capacity = 20, count = 21;
    static constexpr unsigned sp = 2, link = 1;

    static std::uint32_t i(std::uint32_t op, unsigned dst, unsigned src, int immediate) {
        return op | (dst << 7) | (src << 15) |
               ((static_cast<std::uint32_t>(immediate) & 0xfff) << 20);
    }
    void immediate(unsigned dst, std::uint64_t value) {
        if (value <= 2047 || value >= UINT64_MAX - 2047) {
            const auto part = static_cast<int>(value & 0xfff);
            add_imm(dst, zero, part < 2048 ? part : part - 4096);
            return;
        }
        immediate(dst, value >> 11);
        word(i(0x1013, dst, dst, 11));   // slli
        if ((value & 0x7ff) != 0) add_imm(dst, dst, static_cast<int>(value & 0x7ff));
    }
    void add_imm(unsigned dst, unsigned src, int value) { word(i(0x13, dst, src, value)); }
    void move(unsigned dst, unsigned src) { add_imm(dst, src, 0); }
    void unsigned32(unsigned dst, unsigned src) {
        word(i(0x1013, dst, src, 32)); // slli
        word(i(0x5013, dst, dst, 32)); // srli
    }
    void integer(IntegerOp op, unsigned dst, unsigned lhs, unsigned rhs) {
        constexpr std::uint32_t ops[] = {0x33, 0x40000033, 0x02000033, 0x7033, 0x6033, 0x4033};
        word(ops[static_cast<unsigned>(op)] | (rhs << 20) | (lhs << 15) | (dst << 7));
    }
    int indirect_offset(unsigned& base, unsigned offset) {
        if (offset <= 2047) return static_cast<int>(offset);
        immediate(address, offset);
        integer(IntegerOp::add, address, base, address);
        base = address;
        return 0;
    }
    void load_from(std::uint32_t op, unsigned dst, unsigned base, unsigned off) {
        const int offset = indirect_offset(base, off);
        word(i(op, dst, base, offset));
    }
    void store_to(std::uint32_t op, unsigned src, unsigned base, unsigned off) {
        const auto offset = static_cast<unsigned>(indirect_offset(base, off));
        word(op | (src << 20) | (base << 15) | ((offset & 31) << 7) | ((offset >> 5) << 25));
    }
    void load(unsigned dst, unsigned base, unsigned off, bool wide = true) {
        load_from(wide ? 0x3003 : 0x6003, dst, base, off); // ld / lwu
    }
    void store(unsigned src, unsigned base, unsigned off, bool wide = true) {
        store_to(wide ? 0x3023 : 0x2023, src, base, off); // sd / sw
    }
    void float_op(FloatOp op, unsigned base, unsigned dst, unsigned lhs, unsigned rhs) {
        constexpr std::uint32_t ops[] = {0x02007053, 0x0a007053, 0x12007053, 0x1a007053};
        load_from(0x3007, 0, base, lhs); // fld ft0
        load_from(0x3007, 1, base, rhs); // fld ft1
        word(ops[static_cast<unsigned>(op)] | (1u << 20)); // fop.d ft0,ft0,ft1
        store_to(0x3027, 0, base, dst); // fsd ft0
    }
    void float_compare(FloatCompare op, unsigned dst, unsigned base, unsigned lhs, unsigned rhs) {
        constexpr std::uint32_t ops[] = {0xa2102053, 0xa2102053, 0xa2101053, 0xa2100053};
        load_from(0x3007, 0, base, lhs);
        load_from(0x3007, 1, base, rhs);
        word(ops[static_cast<unsigned>(op)] | (dst << 7));
        if (op == FloatCompare::ne) word(i(0x4013, dst, dst, 1)); // xori
    }
    void jump(std::size_t target) {
        add_fixup(target);
        word(0x17 | (address << 7)); // auipc address,hi
        word(i(0x67, zero, address, 0)); // jalr zero,lo(address)
    }
    void branch(Condition condition, unsigned lhs, unsigned rhs, std::size_t target) {
        constexpr unsigned inverse[] = {1, 0, 5, 4, 7, 6};
        // B-immediate +12: skip the two instructions in the long jump.
        word(0x663 | (inverse[static_cast<unsigned>(condition)] << 12) | (rhs << 20) | (lhs << 15));
        jump(target);
    }
    void entry_marker() {}
    void tail_marker() {}
    void jump_tail(unsigned reg) { word(i(0x67, zero, reg, 8)); }
    void call(unsigned reg) { word(i(0x67, link, reg, 0)); }
    void ret() { word(i(0x67, zero, link, 0)); }
    bool resolve() {
        for (const Fixup& fix : fixups) {
            const auto delta = (static_cast<std::int64_t>(labels[fix.label]) -
                                static_cast<std::int64_t>(fix.offset)) * 4;
            if (delta < -0x80000000LL || delta > 0x7ffff7ffLL) return false;
            const auto bits = static_cast<std::uint32_t>(delta);
            words[fix.offset] |= (bits + 0x800) & 0xfffff000;
            words[fix.offset + 1] |= (bits & 0xfff) << 20;
        }
        return true;
    }
};

} // namespace ccamr::native_risc::detail
