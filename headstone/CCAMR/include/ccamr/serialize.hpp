#pragma once
/// @file serialize.hpp
/// @implstring Versioned binary container for the format-1 semantic IR.
///
/// Layout (all integers little-endian, explicitly encoded byte by byte, no
/// host endianness or struct padding is observable):
///
///   magic     4 bytes  "CCIR"
///   version   u16      1 (without operand names) or 2
///   flags     u16      0 (reserved, must be zero)
///   body_size u32      exact byte count that follows the header
///   crc32     u32      IEEE CRC-32 of the body
///   body      ...
///   trailer   4 bytes  "CCIX"
///
/// The body starts with `u32 source_name_len + bytes`, `u32 main`, then the
/// constant pool, then the prototypes; every count is checked against the
/// caller's `Limits` *before* allocating, every nested index is range checked
/// while decoding, and the decoded module is run through `ir::verify` before it
/// is returned. Truncated input, an unknown version, a size/CRC mismatch, a
/// non-canonical payload or any verifier error is reported structurally and no
/// module is exposed. Version 2 extends each instruction with a presence byte
/// and, when set, two name-kind bytes each followed by a length-prefixed name.
/// The encoder still writes version 1 when no instruction has names.
#include "diagnostic.hpp"
#include "ir.hpp"
#include "ir_verify.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr {
namespace ir {

/// Latest binary container version. Version 2 keeps the semantic IR version
/// and adds serialized source-level diagnostic information.
constexpr std::uint16_t kSerializeVersion = 2;

/// Hard upper bound for one encoded module (64 MiB). Callers with a smaller
/// budget pass tighter `Limits`; the smaller bound wins.
constexpr std::size_t kMaxSerializedBytes = 64u * 1024u * 1024u;

struct SerializeError {
    std::size_t offset = 0;
    std::string message;
};

struct DeserializeResult {
    Module module;
    std::vector<SerializeError> errors;
    bool ok() const noexcept { return errors.empty(); }
};

namespace serialize_detail {

inline std::uint32_t crc32(std::string_view bytes) noexcept {
    std::uint32_t crc = 0xffffffffu;
    for (char raw : bytes) {
        crc ^= static_cast<std::uint8_t>(raw);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

class Writer {
public:
    std::vector<std::uint8_t> data;

    void u8(std::uint8_t value) { data.push_back(value); }
    void u16(std::uint16_t value) {
        u8(static_cast<std::uint8_t>(value & 0xff));
        u8(static_cast<std::uint8_t>((value >> 8) & 0xff));
    }
    void u32(std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) u8(static_cast<std::uint8_t>(value >> shift));
    }
    void i32(std::int32_t value) { u32(static_cast<std::uint32_t>(value)); }
    void u64(std::uint64_t value) {
        for (int shift = 0; shift < 64; shift += 8) u8(static_cast<std::uint8_t>(value >> shift));
    }
    void bytes(std::string_view text) {
        u32(static_cast<std::uint32_t>(text.size()));
        data.insert(data.end(), text.begin(), text.end());
    }
    void span(const Span& value) {
        u64(value.begin.offset);
        u64(value.begin.line);
        u64(value.begin.column);
        u64(value.end.offset);
        u64(value.end.line);
        u64(value.end.column);
    }
};

class Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}
    std::size_t offset() const noexcept { return offset_; }
    bool ok() const noexcept { return ok_; }
    void fail(std::string message) {
        if (ok_) errors_.push_back({offset_, std::move(message)});
        ok_ = false;
    }
    const std::vector<SerializeError>& errors() const noexcept { return errors_; }

    bool need(std::size_t count) {
        if (!ok_) return false;
        if (count > size_ - offset_) {
            fail("truncated input");
            return false;
        }
        return true;
    }
    std::uint8_t u8() {
        if (!need(1)) return 0;
        return data_[offset_++];
    }
    std::uint16_t u16() {
        const std::uint16_t lo = u8();
        const std::uint16_t hi = u8();
        return static_cast<std::uint16_t>(lo | (hi << 8));
    }
    std::uint32_t u32() {
        std::uint32_t value = 0;
        for (int shift = 0; shift < 32; shift += 8) value |= static_cast<std::uint32_t>(u8()) << shift;
        return value;
    }
    std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    std::uint64_t u64() {
        std::uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 8) value |= static_cast<std::uint64_t>(u8()) << shift;
        return value;
    }
    std::size_t position() const noexcept { return offset_; }
    std::string string(std::size_t max_bytes, const char* what) {
        const std::uint32_t length = u32();
        if (!ok_) return {};
        if (length > max_bytes) {
            fail(std::string(what) + " exceeds the configured byte limit");
            return {};
        }
        if (!need(length)) return {};
        std::string out(reinterpret_cast<const char*>(data_ + offset_), length);
        offset_ += length;
        return out;
    }
    Span span() {
        Span value;
        value.begin.offset = static_cast<std::size_t>(u64());
        value.begin.line = static_cast<std::size_t>(u64());
        value.begin.column = static_cast<std::size_t>(u64());
        value.end.offset = static_cast<std::size_t>(u64());
        value.end.line = static_cast<std::size_t>(u64());
        value.end.column = static_cast<std::size_t>(u64());
        return value;
    }

private:
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t offset_ = 0;
    bool ok_ = true;
    std::vector<SerializeError> errors_;
};

}  // namespace serialize_detail

/// Encode a module. The module is verified first; a module with verifier errors
/// is rejected with `ErrorCategory::internal` (never serialized unchecked).
inline std::vector<std::uint8_t> serialize(const Module& module, const Limits& limits = {}) {
    const VerifyReport report = verify(module, limits);
    if (!report.ok()) {
        for (const VerifyDiagnostic& diagnostic : report.diagnostics) {
            if (diagnostic.severity != Severity::error) continue;
            throw Error(diagnostic.span,
                        std::string("refusing to serialize an invalid module [") +
                            verify_rule_name(diagnostic.rule) + "]: " + diagnostic.message,
                        ErrorCategory::internal);
        }
    }
    bool has_operand_names = false;
    for (const Proto& proto : module.protos)
        for (const Block& block : proto.blocks)
            for (const Instr& instr : block.instructions)
                has_operand_names = has_operand_names || instr.diagnostic != 0;
    serialize_detail::Writer body;
    body.bytes(module.source_name);
    body.u32(module.main);
    body.u32(static_cast<std::uint32_t>(module.constants.size()));
    for (const Constant& constant : module.constants) {
        body.u8(static_cast<std::uint8_t>(constant.kind));
        switch (constant.kind) {
        case ConstantKind::nil: break;
        case ConstantKind::boolean: body.u8(constant.boolean ? 1 : 0); break;
        case ConstantKind::integer: body.u64(static_cast<std::uint64_t>(constant.integer)); break;
        case ConstantKind::floating: {
            std::uint64_t bits = 0;
            static_assert(sizeof(bits) == sizeof(constant.floating), "double must be 64-bit");
            std::memcpy(&bits, &constant.floating, sizeof bits);
            body.u64(bits);
            break;
        }
        case ConstantKind::string: body.bytes(constant.string); break;
        }
    }
    body.u32(static_cast<std::uint32_t>(module.protos.size()));
    for (const Proto& proto : module.protos) {
        body.bytes(proto.name);
        body.u32(proto.parent);
        body.u8(proto.vararg ? 1 : 0);
        body.u32(proto.num_params);
        body.u32(proto.num_registers);
        body.u32(static_cast<std::uint32_t>(proto.upvalues.size()));
        for (const Upvalue& up : proto.upvalues) {
            body.bytes(up.name);
            body.u8(static_cast<std::uint8_t>(up.source));
            body.u32(up.index);
        }
        body.u32(static_cast<std::uint32_t>(proto.gc_roots.size()));
        for (const GcRoot& root : proto.gc_roots) {
            body.u32(root.first);
            body.u32(root.count);
        }
        body.span(proto.span);
        body.u32(static_cast<std::uint32_t>(proto.blocks.size()));
        for (const Block& block : proto.blocks) {
            body.u32(block.id);
            body.bytes(block.label);
            body.u32(block.local_base);
            body.span(block.span);
            body.u32(static_cast<std::uint32_t>(block.instructions.size()));
            for (const Instr& instr : block.instructions) {
                body.u8(static_cast<std::uint8_t>(instr.op));
                body.i32(instr.a);
                body.i32(instr.b);
                body.i32(instr.c);
                body.i32(instr.aux);
                body.span(instr.span);
                if (has_operand_names) {
                    body.u8(instr.diagnostic != 0 ? 1 : 0);
                    if (instr.diagnostic != 0) {
                        const auto& names = proto.operand_names[instr.diagnostic - 1];
                        for (const auto* name : {&names.first, &names.second}) {
                            body.u8(static_cast<std::uint8_t>(name->kind));
                            if (name->text.size() > kMaxSerializedBytes)
                                throw Error(instr.span, "operand diagnostic name exceeds 64 MiB",
                                            ErrorCategory::limit);
                            body.bytes(name->text);
                        }
                    }
                }
            }
        }
    }
    if (body.data.size() > kMaxSerializedBytes)
        throw Error(Span{}, "serialized module exceeds 64 MiB", ErrorCategory::limit);
    const std::string_view body_view(reinterpret_cast<const char*>(body.data.data()),
                                     body.data.size());
    serialize_detail::Writer out;
    out.u8('C'); out.u8('C'); out.u8('I'); out.u8('R');
    out.u16(has_operand_names ? kSerializeVersion : 1);
    out.u16(0);
    out.u32(static_cast<std::uint32_t>(body.data.size()));
    out.u32(serialize_detail::crc32(body_view));
    out.data.insert(out.data.end(), body.data.begin(), body.data.end());
    out.u8('C'); out.u8('C'); out.u8('I'); out.u8('X');
    if (out.data.size() > kMaxSerializedBytes)
        throw Error(Span{}, "serialized module exceeds 64 MiB", ErrorCategory::limit);
    return std::move(out.data);
}

/// Decode and verify a module. Never throws on hostile input; all failures are
/// returned in `errors`.
inline DeserializeResult deserialize(const std::uint8_t* data, std::size_t size,
                                     const Limits& limits = {}) {
    using namespace serialize_detail;
    DeserializeResult result;
    const auto fail = [&](std::size_t offset, std::string message) {
        result.errors.push_back({offset, std::move(message)});
        return result;
    };
    if (size > kMaxSerializedBytes) return fail(0, "input exceeds 64 MiB");
    Reader reader(data, size);
    if (!reader.need(4)) return fail(0, "input is shorter than the magic");
    const char magic[4] = {static_cast<char>(reader.u8()), static_cast<char>(reader.u8()),
                           static_cast<char>(reader.u8()), static_cast<char>(reader.u8())};
    if (magic[0] != 'C' || magic[1] != 'C' || magic[2] != 'I' || magic[3] != 'R')
        return fail(0, "bad magic (expected CCIR)");
    const std::uint16_t version = reader.u16();
    const std::uint16_t flags = reader.u16();
    const std::uint32_t body_size = reader.u32();
    const std::uint32_t expected_crc = reader.u32();
    if (!reader.ok()) return fail(8, "truncated header");
    if (version != 1 && version != kSerializeVersion)
        return fail(4, "unsupported serialization version " + std::to_string(version));
    if (flags != 0) return fail(6, "reserved header flags must be zero");
    const std::size_t header = reader.position();
    if (body_size > size - header || size - header - body_size < 4)
        return fail(header, "truncated body or missing trailer");
    const std::string_view body(reinterpret_cast<const char*>(data + header), body_size);
    if (crc32(body) != expected_crc) return fail(8, "body CRC-32 mismatch (corrupted input)");
    const std::size_t trailer_at = header + body_size;
    if (data[trailer_at] != 'C' || data[trailer_at + 1] != 'C' ||
        data[trailer_at + 2] != 'I' || data[trailer_at + 3] != 'X')
        return fail(trailer_at, "bad trailer (expected CCIX)");
    if (size != trailer_at + 4) return fail(trailer_at + 4, "trailing bytes after trailer");
    Reader in(data + header, body_size);
    Module& module = result.module;
    module.format_version = kFormatVersion;
    module.source_name = in.string(limits.string_bytes, "source name");
    module.main = in.u32();
    const std::uint32_t constant_count = in.u32();
    if (constant_count > limits.tokens) return fail(in.position(), "constant pool exceeds Limits::tokens");
    module.constants.reserve(constant_count);
    for (std::uint32_t i = 0; i < constant_count && in.ok(); ++i) {
        Constant constant;
        constant.kind = static_cast<ConstantKind>(in.u8());
        switch (constant.kind) {
        case ConstantKind::nil: break;
        case ConstantKind::boolean: constant.boolean = in.u8() != 0; break;
        case ConstantKind::integer: constant.integer = static_cast<std::int64_t>(in.u64()); break;
        case ConstantKind::floating: {
            const std::uint64_t bits = in.u64();
            std::memcpy(&constant.floating, &bits, sizeof constant.floating);
            break;
        }
        case ConstantKind::string: constant.string = in.string(limits.string_bytes, "string constant"); break;
        default: return fail(in.position(), "unknown constant kind");
        }
        module.constants.push_back(std::move(constant));
    }
    const std::uint32_t proto_count = in.u32();
    if (proto_count > limits.tokens) return fail(in.position(), "too many prototypes");
    module.protos.reserve(proto_count);
    auto diagnostic_bytes_left = diagnostic_detail::operand_name_budget(limits);
    for (std::uint32_t p = 0; p < proto_count && in.ok(); ++p) {
        Proto proto;
        proto.name = in.string(limits.string_bytes, "prototype name");
        proto.parent = in.u32();
        proto.vararg = in.u8() != 0;
        proto.num_params = in.u32();
        proto.num_registers = in.u32();
        const std::uint32_t upvalue_count = in.u32();
        if (upvalue_count > 256) return fail(in.position(), "too many upvalues");
        proto.upvalues.reserve(upvalue_count);
        for (std::uint32_t u = 0; u < upvalue_count && in.ok(); ++u) {
            Upvalue up;
            up.name = in.string(limits.string_bytes, "upvalue name");
            up.source = static_cast<UpvalueSource>(in.u8());
            up.index = in.u32();
            if (up.source != UpvalueSource::parent_register &&
                up.source != UpvalueSource::parent_upvalue)
                return fail(in.position(), "unknown upvalue source");
            proto.upvalues.push_back(std::move(up));
        }
        const std::uint32_t root_count = in.u32();
        if (root_count > limits.instructions) return fail(in.position(), "too many GC roots");
        proto.gc_roots.reserve(root_count);
        for (std::uint32_t r = 0; r < root_count && in.ok(); ++r)
            proto.gc_roots.push_back({in.u32(), in.u32()});
        proto.span = in.span();
        const std::uint32_t block_count = in.u32();
        if (block_count > limits.instructions) return fail(in.position(), "too many blocks");
        proto.blocks.reserve(block_count);
        for (std::uint32_t b = 0; b < block_count && in.ok(); ++b) {
            Block block;
            block.id = in.u32();
            block.label = in.string(limits.string_bytes, "block label");
            block.local_base = in.u32();
            block.span = in.span();
            const std::uint32_t instr_count = in.u32();
            if (instr_count > limits.instructions) return fail(in.position(), "too many instructions in a block");
            block.instructions.reserve(instr_count);
            for (std::uint32_t i = 0; i < instr_count && in.ok(); ++i) {
                Instr instr;
                const std::uint8_t opcode = in.u8();
                if (opcode >= static_cast<std::uint8_t>(Op::count))
                    return fail(in.position(), "unknown opcode");
                instr.op = static_cast<Op>(opcode);
                instr.a = in.i32();
                instr.b = in.i32();
                instr.c = in.i32();
                instr.aux = in.i32();
                instr.span = in.span();
                if (version == kSerializeVersion) {
                    const auto present = in.u8();
                    if (present > 1) return fail(in.position(), "invalid operand diagnostic flag");
                    if (present == 1) {
                        diagnostic_detail::OperandNames names;
                        for (auto* name : {&names.first, &names.second}) {
                            name->kind = static_cast<diagnostic_detail::NameKind>(in.u8());
                            if (name->kind > diagnostic_detail::NameKind::constant)
                                return fail(in.position(), "invalid operand diagnostic name kind");
                            name->text = in.string(diagnostic_bytes_left, "operand diagnostic name");
                            diagnostic_bytes_left -= name->text.size();
                        }
                        proto.operand_names.push_back(std::move(names));
                        instr.diagnostic = static_cast<std::uint32_t>(proto.operand_names.size());
                    }
                }
                block.instructions.push_back(instr);
            }
            proto.blocks.push_back(std::move(block));
        }
        module.protos.push_back(std::move(proto));
    }
    if (!in.ok()) {
        result.errors.insert(result.errors.end(), in.errors().begin(), in.errors().end());
        return result;
    }
    if (in.position() != body.size())
        return fail(in.position(), "unconsumed bytes at the end of the body");
    const VerifyReport report = verify(module, limits);
    if (!report.ok()) {
        for (const VerifyDiagnostic& diagnostic : report.diagnostics) {
            if (diagnostic.severity != Severity::error) continue;
            result.errors.push_back({0, std::string("verification failed [") +
                                            verify_rule_name(diagnostic.rule) + "]: " +
                                            diagnostic.message});
        }
    }
    return result;
}

inline DeserializeResult deserialize(std::string_view bytes, const Limits& limits = {}) {
    return deserialize(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), limits);
}

inline DeserializeResult deserialize(const std::vector<std::uint8_t>& bytes,
                                     const Limits& limits = {}) {
    return deserialize(bytes.data(), bytes.size(), limits);
}

}  // namespace ir
}  // namespace ccamr
