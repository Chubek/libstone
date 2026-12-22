#include "math_font.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

using namespace quotex::math_font;

static void u16(std::vector<std::uint8_t>& b, std::size_t p, unsigned n) {
    b[p] = n >> 8; b[p + 1] = n;
}
static void u32(std::vector<std::uint8_t>& b, std::size_t p, unsigned n) {
    u16(b, p, n >> 16); u16(b, p + 2, n);
}
static std::vector<std::uint8_t> fixture() {
    std::vector<std::uint8_t> b(28 + 10 + 214);
    u32(b, 0, 0x10000); u16(b, 4, 1);
    std::memcpy(b.data() + 12, "MATH", 4);
    u32(b, 20, 28); u32(b, 24, 224);
    u16(b, 28, 1); u16(b, 32, 10);
    u16(b, 38, 80); u16(b, 40, 60);
    u16(b, 42, 1500); u16(b, 44, 1200);
    u16(b, 46, 0xfff6); u16(b, 50, 250);
    u16(b, 38 + 8 + 34 * 4, 42);
    u16(b, 38 + 212, 65);
    return b;
}
int main(int argc, char** argv) {
    auto b = fixture();
    MathConstants c{};
    assert(read_constants(b, 0, c) == Result::ok);
    assert(c.script_percent_scale_down == 80 && c.script_script_percent_scale_down == 60);
    assert(c.delimited_sub_formula_min_height == 1500 && c.display_operator_min_height == 1200);
    assert(c.get(Constant::math_leading) == -10 && c.get(Constant::axis_height) == 250);
    assert(c.get(Constant::fraction_rule_thickness) == 42 && c.radical_degree_bottom_raise_percent == 65);
    assert(read_constants(b, 1, c) == Result::invalid_font);
    for (std::size_t n = 0; n < b.size(); ++n) {
        MathConstants saved = c;
        assert(read_constants(std::span(b).first(n), 0, c) != Result::ok);
        assert(c.values == saved.values && c.script_percent_scale_down == saved.script_percent_scale_down);
    }
    auto m = b; u16(m, 32, 9);
    assert(read_constants(m, 0, c) == Result::malformed_math);
    m = b; u16(m, 32, 0xffff);
    assert(read_constants(m, 0, c) == Result::malformed_math);
    m = b; u16(m, 30, 1);
    assert(read_constants(m, 0, c) == Result::unsupported);
    m = b; u16(m, 48, 1);
    assert(read_constants(m, 0, c) == Result::unsupported);
    m = b; std::memcpy(m.data() + 12, "head", 4);
    assert(read_constants(m, 0, c) == Result::missing_math);
    m = b; u32(m, 20, 0xffffffff);
    assert(read_constants(m, 0, c) == Result::invalid_font);
    assert(c.get(Constant::axis_height) == 250);
    // Collection table offsets are absolute, not relative to the face.
    std::vector<std::uint8_t> ttc(16 + b.size());
    std::memcpy(ttc.data(), "ttcf", 4);
    u32(ttc, 4, 0x10000); u32(ttc, 8, 1); u32(ttc, 12, 16);
    std::memcpy(ttc.data() + 16, b.data(), b.size());
    u32(ttc, 16 + 20, 44);
    assert(read_constants(ttc, 0, c) == Result::ok);
    assert(c.get(Constant::axis_height) == 250);
    assert(read_constants(ttc, 1, c) == Result::invalid_font);

    // Optional real fixture: /usr/share/fonts/noto/NotoSansMath-Regular.ttf.
    // Expected values independently read using fontTools.
    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        assert(in);
        std::vector<std::uint8_t> real((std::istreambuf_iterator<char>(in)), {});
        assert(read_constants(real, 0, c) == Result::ok);
        assert(c.script_percent_scale_down == 60 && c.script_script_percent_scale_down == 50);
        assert(c.get(Constant::axis_height) == 278);
        assert(c.get(Constant::fraction_rule_thickness) == 71);
        assert(c.radical_degree_bottom_raise_percent == 56);
    }
}
