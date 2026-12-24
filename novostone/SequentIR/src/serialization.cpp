#include "sequentir/serialization.hpp"
#include <cstdint>
#include <limits>

namespace sequentir {
std::string serialize_binary(const Program& p, std::size_t max_bytes) {
    if (max_bytes < binary_header_size) throw Error("binary output exceeds limit");
    auto text = serialize(p);
    if (text.size() > binary_payload_limit) throw Error("binary payload exceeds 8 MiB");
    if (text.size() > max_bytes - binary_header_size)
        throw Error("binary output exceeds limit");
    if constexpr (sizeof(std::size_t) > sizeof(std::uint64_t)) {
        if (text.size() > std::numeric_limits<std::uint64_t>::max())
            throw Error("binary payload too large");
    }
    auto size = static_cast<std::uint64_t>(text.size());
    std::string result("SQIR", 4);
    for (int shift = 56; shift >= 0; shift -= 8)
        result.push_back(static_cast<char>((size >> shift) & 0xff));
    result += text;
    return result;
}

Program deserialize_binary(std::string_view data, std::size_t max_bytes) {
    if (data.size() > max_bytes) throw Error("binary input exceeds limit");
    if (data.size() < binary_header_size) throw Error("truncated binary header");
    if (data.substr(0, 4) != "SQIR") throw Error("invalid binary magic");
    std::uint64_t length = 0;
    for (std::size_t i = 4; i < binary_header_size; ++i)
        length = (length << 8) | static_cast<unsigned char>(data[i]);
    if (length != data.size() - binary_header_size)
        throw Error("binary payload length mismatch");
    // parse() enforces its own 8 MiB limit and verifies the resulting program.
    // Check first to avoid copying an oversized payload.
    if (length > binary_payload_limit) throw Error("binary payload exceeds 8 MiB");
    return parse(std::string(data.substr(binary_header_size)));
}
}
