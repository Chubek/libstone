#pragma once
#include <array>
#include <string_view>

namespace smtlib2 {

/// Opt-in requirement for an explicit set-logic before context commands.
enum class LogicMode { compatibility, require_explicit };

/// Executable fragment capabilities, not a claim of full logic support.
struct LogicCapabilities {
    std::string_view name;
    bool bool_sort;
    bool bitvector_sort;
    bool core_functions;
    bool bitvector_functions;
    bool nullary_declarations;
    bool nonnullary_declarations;
    bool boolean_definitions;
    bool quantifiers;
};

/// @implstring Registry of the accepted logic names and the executable subset
/// of each. ALL deliberately retains the compatibility Boolean backend; it
/// does not claim support for all SMT-LIB theories. QF_UF permits nullary
/// declarations but UF with arguments is not implemented. QF_BV admits the
/// implemented fixed-width BV operators, not every SMT-LIB BV operation.
/// The backend type checkers enforce operator signatures and width bounds;
/// unsupported syntax and unimplemented commands are never solved silently.
inline constexpr std::array<LogicCapabilities, 3> logic_registry{{
    {"QF_UF", true, false, true, false, true, false, true, false},
    {"QF_BV", true, true, true, true, true, false, false, false},
    {"ALL", true, false, true, false, true, false, true, false},
}};

inline constexpr const LogicCapabilities* find_logic(std::string_view name) noexcept {
    for (const auto& logic : logic_registry)
        if (logic.name == name) return &logic;
    return nullptr;
}

} // namespace smtlib2
