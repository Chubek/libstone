#include "math_typeset.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace qm = quoinstone::postscript::math;
using namespace quotex::math_font;

static void u16(std::vector<std::uint8_t>& b, std::size_t p, unsigned n) {
    b[p] = n >> 8; b[p + 1] = n;
}
static void u32(std::vector<std::uint8_t>& b, std::size_t p, unsigned n) {
    u16(b, p, n >> 16); u16(b, p + 2, n);
}
static std::vector<std::uint8_t> fixture() {
    std::vector<std::uint8_t> b(268 + 20);
    u32(b, 0, 0x10000); u16(b, 4, 2);
    std::memcpy(b.data() + 12, "MATH", 4); u32(b, 20, 44); u32(b, 24, 224);
    std::memcpy(b.data() + 28, "head", 4); u32(b, 36, 268); u32(b, 40, 20);
    u16(b, 44, 1); u16(b, 48, 10);
    const unsigned c = 54;
    u16(b, c, 80); u16(b, c + 2, 60);
    auto v = [&](int i, int n) { u16(b, c + 8 + i * 4, n); };
    v(1, 250); v(4, 200); v(5, 400); v(6, 100);
    v(7, 400); v(9, 100); v(10, 300); v(11, 150);
    v(28, 500); v(29, 600); v(30, 500); v(31, 600);
    v(32, 100); v(33, 200); v(34, 50); v(35, 100); v(36, 200);
    u16(b, 268 + 18, 1000);
    return b;
}
static bool near(double a, double b) { return std::abs(a-b) < 1e-9; }
int main(int argc, char** argv) {
    auto font = fixture();
    MathConstants constants{};
    std::uint16_t units = 0;
    assert(read_font(font, 0, constants, units) == Result::ok && units == 1000);
    auto saved = constants;
    u16(font, 286, 0);
    assert(read_font(font, 0, constants, units) == Result::invalid_font);
    assert(units == 1000 && constants.values == saved.values);
    auto measure = [](std::string_view, double size, bool) {
        return qm::Metrics{size * .5, size * .7, size * .2};
    };
    qm::Node a{qm::Kind::identifier, "x", {}}, d{qm::Kind::number, "2", {}};
    qm::Formula f{{qm::Kind::fraction, "", {a, d}}, false};
    auto box = typeset(f, 10, measure, constants, units);
    assert(box.text.size() == 2 && box.rules.size() == 1);
    assert(near(box.text[0].size, 8) && near(box.rules[0].height, .5));
    assert(near(box.rules[0].y, 2.25));
    assert(box.text[0].y - 1.6 >= 2.75 + 1.0 - 1e-9);
    assert(box.text[1].y + 5.6 <= 2.25 - 1.0 + 1e-9);
    auto other = constants;
    other.values[34] = 100;
    assert(near(typeset(f, 10, measure, other, units).rules[0].height, 1));
    f.display = true;
    auto display = typeset(f, 10, measure, constants, units);
    assert(display.text[0].y > box.text[0].y);
    assert(display.text[1].y < box.text[1].y);
    f.root = {qm::Kind::subsup, "", {a, d, d}};
    box = typeset(f, 10, measure, constants, units);
    assert(box.text.size() == 3 && near(box.text[1].size, 8));
    assert(box.text[2].y - 1.6 - (box.text[1].y + 5.6) >= 1.5 - 1e-9);
    f.root = {qm::Kind::radical, "", {a}};
    bool threw = false;
    try { (void)typeset(f, 10, measure, constants, units); }
    catch (const std::runtime_error&) { threw = true; }
    assert(!threw);
    if (argc > 1) {
        std::ifstream in(argv[1], std::ios::binary);
        assert(in);
        std::vector<std::uint8_t> real((std::istreambuf_iterator<char>(in)), {});
        assert(read_font(real, 0, constants, units) == Result::ok);
        f.display=false;
        f.root = {qm::Kind::fraction, "", {a, d}};
        box = typeset(f, 10, measure, constants, units);
        assert(near(box.rules[0].height, 10.0 * constants.values[34] / units));
        assert(near(box.text[0].size, 10.0 * constants.script_percent_scale_down / 100));
    }
}
