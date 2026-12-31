#pragma once
// Optional libffi-backed, checked integer binding for dynamically typed hosts.
#include <dynidl/krnidl.hpp>
#include <ffi.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <variant>

namespace tourchstone::dynidl {
enum class IntegerKind { none, boolean, i8, u8, i16, u16, i32, u32, i64, u64 };
inline std::optional<IntegerKind> integer_kind(const Json& type, const Json& target) {
    if (!type.is_object() || type.value("pointers", 1u) || type.value("has_extent", true)) return {};
    const auto s = type.value("spelling", std::string{});
    if (s == "void") return IntegerKind::none;
    if (s == "bool" || s == "_Bool") return sizeof(bool) == 1 && CHAR_BIT == 8 ? std::optional{IntegerKind::boolean} : std::nullopt;
    unsigned bits = 0;
    bool uns = false;
    if (s == "char") { bits = target.at("char_bits"); uns = !target.at("char_signed").get<bool>(); }
    else if (s == "signed char" || s == "unsigned char") { bits = target.at("char_bits"); uns = s == "unsigned char"; }
    else if (s == "short" || s == "short int" || s == "signed short" || s == "signed short int" || s == "unsigned short" || s == "unsigned short int") { bits = target.at("short_bits"); uns = s.starts_with("unsigned"); }
    else if (s == "int" || s == "signed int" || s == "unsigned int" || s == "signed" || s == "unsigned") { bits = target.at("int_bits"); uns = s.starts_with("unsigned"); }
    else if (s == "long" || s == "long int" || s == "signed long" || s == "signed long int" || s == "unsigned long" || s == "unsigned long int") { bits = target.at("long_bits"); uns = s.starts_with("unsigned"); }
    else if (s == "long long" || s == "long long int" || s == "signed long long" || s == "signed long long int" || s == "unsigned long long" || s == "unsigned long long int") { bits = target.at("long_long_bits"); uns = s.starts_with("unsigned"); }
    else return {};
    // Shiba's plain char spelling is independent of the target signedness bit.
    if (s != "char" && (!type.contains("unsigned") || type.at("unsigned") != uns)) return {};
    switch (bits) {
    case 8: return uns ? IntegerKind::u8 : IntegerKind::i8;
    case 16: return uns ? IntegerKind::u16 : IntegerKind::i16;
    case 32: return uns ? IntegerKind::u32 : IntegerKind::i32;
    case 64: return uns ? IntegerKind::u64 : IntegerKind::i64;
    default: return {};
    }
}
struct IntegerSignature {
    IntegerKind result;
    std::vector<IntegerKind> arguments;
    bool operator==(const IntegerSignature&) const = default;
};
inline std::optional<IntegerSignature> integer_signature(const Json& f, const Json& target, std::size_t max_arity = 8) {
    if (!f.value("definition", false) || f.value("variadic", true) || f.value("call_abi", std::string{}) != "c-default") return {};
    const auto& params = f.at("parameters");
    if (!params.is_array() || params.size() > max_arity) return {};
    auto result = integer_kind(f.at("return_type"), target);
    if (!result) return {};
    IntegerSignature sig{*result, {}};
    for (const auto& p : params) {
        auto kind = integer_kind(p.at("type"), target);
        if (!kind || *kind == IntegerKind::none) return {};
        sig.arguments.push_back(*kind);
    }
    return sig;
}
class IntegerFunction {
    using Slot = std::variant<std::int8_t, std::uint8_t, std::int16_t, std::uint16_t,
                              std::int32_t, std::uint32_t, std::int64_t, std::uint64_t>;
    static ffi_type* ffi(IntegerKind k) {
        switch (k) {
        case IntegerKind::none: return &ffi_type_void;
        case IntegerKind::boolean: case IntegerKind::u8: return &ffi_type_uint8;
        case IntegerKind::i8: return &ffi_type_sint8;
        case IntegerKind::u16: return &ffi_type_uint16;
        case IntegerKind::i16: return &ffi_type_sint16;
        case IntegerKind::u32: return &ffi_type_uint32;
        case IntegerKind::i32: return &ffi_type_sint32;
        case IntegerKind::u64: return &ffi_type_uint64;
        case IntegerKind::i64: return &ffi_type_sint64;
        }
        throw Error("unsupported KrnIDL integer type");
    }
    template<class T> static T checked(std::int64_t v) {
        if constexpr (std::is_unsigned_v<T>) {
            if (v < 0 || static_cast<std::uint64_t>(v) > std::numeric_limits<T>::max())
                throw Error("KrnIDL argument outside unsigned integer range");
        } else if (v < std::numeric_limits<T>::min() || v > std::numeric_limits<T>::max())
            throw Error("KrnIDL argument outside signed integer range");
        return static_cast<T>(v);
    }
    static Slot argument(IntegerKind k, std::int64_t v) {
        switch (k) {
        case IntegerKind::boolean: if (v != 0 && v != 1) throw Error("KrnIDL boolean must be 0 or 1"); [[fallthrough]];
        case IntegerKind::u8: return checked<std::uint8_t>(v);
        case IntegerKind::i8: return checked<std::int8_t>(v);
        case IntegerKind::u16: return checked<std::uint16_t>(v);
        case IntegerKind::i16: return checked<std::int16_t>(v);
        case IntegerKind::u32: return checked<std::uint32_t>(v);
        case IntegerKind::i32: return checked<std::int32_t>(v);
        case IntegerKind::u64: return checked<std::uint64_t>(v);
        case IntegerKind::i64: return v;
        default: throw Error("invalid KrnIDL argument type");
        }
    }
    Handle handle_;
    IntegerSignature signature_;
    void* address_ = nullptr;
public:
    IntegerFunction(const Library& lib, std::string_view name, const IntegerSignature& expected)
        : handle_(lib.handle_), signature_(expected) {
        const auto& f = lib.interface().function(name);
        auto sig = integer_signature(f, lib.interface().data().at("target"));
        if (!sig || *sig != expected) throw Error("KrnIDL integer signature changed: " + std::string(name));
        check(tdyn_library_symbol(handle_.get(), f.at("symbol").get<std::string>().c_str(), &address_));
        if (!address_) throw Error("null KrnIDL function address");
    }
    std::optional<std::int64_t> operator()(std::span<const std::int64_t> values) const {
        if (values.size() != signature_.arguments.size() || values.size() > 8) throw Error("KrnIDL argument count mismatch");
        std::array<Slot, 8> slots{};
        std::array<ffi_type*, 8> types{};
        std::array<void*, 8> args{};
        for (std::size_t i = 0; i < values.size(); ++i) {
            slots[i] = argument(signature_.arguments[i], values[i]);
            types[i] = ffi(signature_.arguments[i]);
            args[i] = std::visit([](auto& v) -> void* { return &v; }, slots[i]);
        }
        ffi_cif cif{};
        if (ffi_prep_cif(&cif, FFI_DEFAULT_ABI, static_cast<unsigned>(values.size()), ffi(signature_.result), types.data()) != FFI_OK)
            throw Error("libffi rejected KrnIDL signature");
        // libffi widens integral results smaller than ffi_arg into a full
        // register-sized slot. Use that representation, not a byte buffer.
        alignas(std::max_align_t) std::array<std::byte, (sizeof(ffi_arg) > 8 ? sizeof(ffi_arg) : 8)> result{};
        ffi_call(&cif, FFI_FN(address_), signature_.result == IntegerKind::none ? nullptr : result.data(), args.data());
        ffi_arg u{}; ffi_sarg i{}; std::uint64_t u64{}; std::int64_t i64{};
        std::memcpy(&u, result.data(), sizeof u);
        std::memcpy(&i, result.data(), sizeof i);
        std::memcpy(&u64, result.data(), sizeof u64);
        std::memcpy(&i64, result.data(), sizeof i64);
        switch (signature_.result) {
        case IntegerKind::none: return {};
        case IntegerKind::boolean: return u ? 1 : 0;
        case IntegerKind::i8: return static_cast<std::int8_t>(i);
        case IntegerKind::i16: return static_cast<std::int16_t>(i);
        case IntegerKind::i32: return static_cast<std::int32_t>(i);
        case IntegerKind::u8: return static_cast<std::uint8_t>(u);
        case IntegerKind::u16: return static_cast<std::uint16_t>(u);
        case IntegerKind::u32: return static_cast<std::uint32_t>(u);
        case IntegerKind::i64: return i64;
        case IntegerKind::u64:
            if (u64 > static_cast<std::uint64_t>(INT64_MAX)) throw Error("KrnIDL result outside signed integer range");
            return static_cast<std::int64_t>(u64);
        }
        throw Error("invalid KrnIDL result type");
    }
};
} // namespace tourchstone::dynidl
