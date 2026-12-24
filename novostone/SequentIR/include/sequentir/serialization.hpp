#pragma once

#include "sequentir/ir.hpp"
#include <cstddef>
#include <string>
#include <string_view>

namespace sequentir {
// Binary format v1: "SQIR", then an unsigned 64-bit big-endian payload
// length, followed by canonical SequentIR v1 text. No trailing bytes.
// The limit applies to the complete envelope, not just its payload. The
// canonical text payload is independently capped at 8 MiB even if the caller
// supplies a larger envelope limit.
constexpr std::size_t binary_header_size = 12;
constexpr std::size_t binary_payload_limit = 8 * 1024 * 1024;
constexpr std::size_t binary_default_limit = binary_payload_limit + binary_header_size;

std::string serialize_binary(const Program&, std::size_t max_bytes = binary_default_limit);
Program deserialize_binary(std::string_view, std::size_t max_bytes = binary_default_limit);

// Structural UTF-8 JSON v1. The input and output limits apply to the entire
// document. Both operations verify the program; see spec/serialization.md.
constexpr std::size_t json_document_limit = 8 * 1024 * 1024;
std::string serialize_json(const Program&, std::size_t max_bytes = json_document_limit);
Program deserialize_json(std::string_view, std::size_t max_bytes = json_document_limit);
}
