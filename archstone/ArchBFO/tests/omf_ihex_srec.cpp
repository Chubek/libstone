#include <archbfo/archbfo.hpp>
#include <iostream>
#include <stdexcept>

using namespace archbfo;

static Bytes ihex(unsigned type, unsigned address, Bytes data) {
    Bytes raw{static_cast<uint8_t>(data.size()), static_cast<uint8_t>(address >> 8),
              static_cast<uint8_t>(address), static_cast<uint8_t>(type)};
    raw.insert(raw.end(), data.begin(), data.end());
    unsigned sum = 0;
    for (auto b : raw) sum += b;
    raw.push_back(static_cast<uint8_t>(-sum));
    const char* digits = "0123456789ABCDEF";
    Bytes result{':'};
    for (auto b : raw) { result.push_back(digits[b >> 4]); result.push_back(digits[b & 15]); }
    result.push_back('\n');
    return result;
}

static Bytes srec(unsigned type, unsigned width, Bytes data) {
    Bytes raw{static_cast<uint8_t>(width + data.size() + 1)};
    raw.insert(raw.end(), width, 0);
    raw.insert(raw.end(), data.begin(), data.end());
    unsigned sum = 0;
    for (auto b : raw) sum += b;
    raw.push_back(static_cast<uint8_t>(~sum));
    const char* digits = "0123456789ABCDEF";
    Bytes result{'S', static_cast<uint8_t>('0' + type)};
    for (auto b : raw) { result.push_back(digits[b >> 4]); result.push_back(digits[b & 15]); }
    result.push_back('\n');
    return result;
}

static void check(const Descriptor& d, const Bytes& input, bool expected) {
    for (const auto& descriptor : {d, decode_bfoir(encode_bfoir(d))}) {
        bool accepted = false;
        try { auto object = decode(descriptor, input); accepted = emit_exact(object) == input; }
        catch (const Error&) {}
        if (accepted != expected) throw std::runtime_error("unexpected record validation result: " + d.name);
    }
}

int main() {
    auto registry = load_catalog("formats");
    const auto& i = *registry.get("ihex");
    check(i, ihex(0, 0x1234, {1, 2}), true);
    check(i, ihex(1, 0x1234, {}), true);
    check(i, ihex(1, 0, {1}), false);
    for (unsigned type : {2, 4}) {
        check(i, ihex(type, 0, {1, 2}), true);
        check(i, ihex(type, 1, {1, 2}), false);
        check(i, ihex(type, 0, {1}), false);
    }
    check(i, ihex(3, 0, {1, 2, 3, 4}), true);
    check(i, ihex(3, 0, {1, 2}), false);
    check(i, ihex(5, 0, {1, 2}), true);
    check(i, ihex(5, 0, {1, 2, 3, 4}), true);
    check(i, ihex(5, 0, {1, 2, 3}), false);
    auto badhex = ihex(0, 0, {1}); badhex[9] = 'Z'; check(i, badhex, false);

    const auto& s = *registry.get("srec");
    for (unsigned type : {0, 1, 2, 3, 5, 6, 7, 8, 9}) {
        unsigned width = (type == 3 || type == 7) ? 4 : (type == 2 || type == 6 || type == 8) ? 3 : 2;
        check(s, srec(type, width, {}), true);
        check(s, srec(type, width, {42}), type < 5);
    }
    auto badsum = srec(1, 2, {1}); badsum[badsum.size()-2] ^= 1; check(s, badsum, false);
    check(s, srec(4, 2, {}), false);

    const auto& o = *registry.get("omf");
    check(o, Bytes{0x80, 2, 0, 0, 0x7e}, true);
    auto omf = decode(o, Bytes{0x80, 2, 0, 0, 0x7e});
    if (omf.entities.front().get("record_offset") != 0 ||
        omf.entities.front().get("record_length") != 2 ||
        omf.entities.front().get("checksum") != 0x7e)
        throw std::runtime_error("incorrect OMF physical record attributes");
    check(o, Bytes{0x80, 2, 0, 0, 0}, true); // omitted checksum
    check(o, Bytes{0x80, 2, 0, 0, 1}, false);
    check(o, Bytes{0x80, 0, 0}, false);
    check(o, Bytes{0x80, 2, 0, 0}, false);
    std::cout << "OMF, Intel HEX and S-record checks passed\n";
}
