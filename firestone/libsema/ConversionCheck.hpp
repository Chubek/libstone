#pragma once
#include "../libir/Common.hpp"

namespace firestone::sema {

enum class ConversionRank { Exact, Widening, ExplicitOnly, Incompatible };

// A conservative scalar policy: implicit conversions preserve every value.
// i1 is boolean, other integer widths are signed. Only binary32/64 floating
// formats have known precision here; equal valid types always match.
inline ConversionRank classify_conversion(const ir::Type& from, const ir::Type& to) {
    using ir::TypeKind;
    if (!from.valid_value() || !to.valid_value()) return ConversionRank::Incompatible;
    if (from == to) return ConversionRank::Exact;
    if (from.kind == TypeKind::Integer && to.kind == TypeKind::Integer) {
        if (!from.name.empty() || !to.name.empty()) return ConversionRank::Incompatible;
        return to.bits > from.bits ? ConversionRank::Widening : ConversionRank::ExplicitOnly;
    }
    auto precision = [](unsigned bits) -> unsigned { return bits == 32 ? 24 : bits == 64 ? 53 : 0; };
    if (from.kind == TypeKind::Float && to.kind == TypeKind::Float) {
        if (!from.name.empty() || !to.name.empty() || !precision(from.bits) || !precision(to.bits))
            return ConversionRank::Incompatible;
        return from.bits < to.bits ? ConversionRank::Widening : ConversionRank::ExplicitOnly;
    }
    if (from.kind == TypeKind::Integer && to.kind == TypeKind::Float) {
        if (!from.name.empty() || !to.name.empty() || !precision(to.bits)) return ConversionRank::Incompatible;
        const auto significant = from.bits == 1 ? 1u : from.bits - 1;
        return significant <= precision(to.bits) ? ConversionRank::Widening : ConversionRank::ExplicitOnly;
    }
    if (from.kind == TypeKind::Float && to.kind == TypeKind::Integer)
        return from.name.empty() && to.name.empty() && precision(from.bits) ? ConversionRank::ExplicitOnly : ConversionRank::Incompatible;
    if (from.kind == TypeKind::Pointer && to.kind == TypeKind::Pointer &&
        (from.name.empty() || to.name.empty())) return ConversionRank::ExplicitOnly;
    return ConversionRank::Incompatible;
}

inline bool conversion_allowed(ConversionRank rank, bool explicit_conversion = false) {
    return rank == ConversionRank::Exact || rank == ConversionRank::Widening ||
           (explicit_conversion && rank == ConversionRank::ExplicitOnly);
}

inline ir::Diagnostics check_conversion(const ir::Type& from, const ir::Type& to, bool explicit_conversion = false) {
    ir::Diagnostics out;
    auto rank = classify_conversion(from, to);
    if (!conversion_allowed(rank, explicit_conversion))
        ir::diagnose(out, rank == ConversionRank::ExplicitOnly ? "conversion.explicit_required" : "conversion.incompatible",
                     rank == ConversionRank::ExplicitOnly ? "conversion requires an explicit operation" : "types are incompatible");
    return out;
}

} // namespace firestone::sema
