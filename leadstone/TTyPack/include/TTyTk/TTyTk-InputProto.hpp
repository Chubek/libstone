#pragma once

#include <TTyTk/TTyTk-Core.hpp>
#include <TTyTk/TTyTk-Automaton.hpp>
#include <TTyTk/TTyTk-KittyProto.hpp>

#include <array>
#include <charconv>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace ttytk::input {

struct Mouse {
    /** @brief SGR button code without modifiers or motion (3 means no button for motion). */
    unsigned button{};
    /** @brief SGR modifier bits: Shift=4, Meta=8, Control=16. */
    unsigned modifiers{};
    /** @brief One-based column in SGR wire coordinates. */
    unsigned x{};
    /** @brief One-based row in SGR wire coordinates. */
    unsigned y{};
    /** @brief A button is pressed, including during a drag; false on release or hover. */
    bool pressed{};
    bool motion{};
};

struct Paste {
    std::string text{};
};

using Event = std::variant<Key, Mouse, Paste>;

namespace detail {

inline constexpr std::string_view paste_start{"\x1B[200~"};
inline constexpr std::string_view paste_end{"\x1B[201~"};
inline constexpr unsigned mouse_button_mask = 3U | 64U | 128U;
inline constexpr unsigned mouse_modifier_mask = 4U | 8U | 16U;

using kitty::detail::number;
using kitty::detail::take;

}  // namespace detail

/** @brief Decode a complete keyboard, SGR (1006), or bracketed-paste report.
 *  A single printable UTF-8 scalar is also accepted as a legacy key.
 */
[[nodiscard]] inline auto decode_seq(const std::string_view sequence) -> Result<Event> {
    constexpr std::string_view csi{"\x1B["};
    if (sequence.starts_with(detail::paste_start)) {
        const auto payload = sequence.substr(detail::paste_start.size());
        const auto end = payload.find(detail::paste_end);
        if (end == std::string_view::npos || end != payload.size() - detail::paste_end.size()) {
            return Error{1, "invalid bracketed paste"};
        }
        return Event{Paste{std::string{payload.substr(0, end)}}};
    }
    const auto prefix = sequence.starts_with(csi) ? csi.size() :
                        sequence.starts_with('\x9B') ? 1U : 0U;
    if (prefix != 0 && sequence.size() > prefix) {
        const auto body = sequence.substr(prefix);
        const auto final = body.back();
        auto parameters = body.substr(0, body.size() - 1);
        if ((final == 'M' || final == 'm') && parameters.starts_with('<')) {
            parameters.remove_prefix(1);
            unsigned encoded{}, x{}, y{};
            if (!detail::number(detail::take(parameters, ';'), encoded) || encoded >= 192 ||
                !detail::number(detail::take(parameters, ';'), x) || x == 0 ||
                !detail::number(parameters, y) || y == 0) {
                return Error{3, "invalid SGR mouse sequence"};
            }
            const auto button = encoded & detail::mouse_button_mask;
            const bool motion = (encoded & 32U) != 0;
            if ((button == 3 && !motion) || (motion && final != 'M')) {
                return Error{3, "invalid SGR mouse button"};
            }
            return Event{Mouse{button, encoded & detail::mouse_modifier_mask, x, y,
                               final == 'M' && button != 3, motion}};
        }
    }
    auto key = kitty::decode_key(sequence);
    if (!key) return key.error();
    return Event{std::move(key).value()};
}

/** @brief Encode a keyboard report using the dedicated Kitty codec. */
[[nodiscard]] inline auto encode_seq(const Key& key) -> Result<std::string> {
    return kitty::encode_key(key);
}

/** @brief Encode a mouse report in xterm's SGR (1006) format. */
[[nodiscard]] inline auto encode_seq(const Mouse& mouse) -> Result<std::string> {
    if ((mouse.button & ~detail::mouse_button_mask) != 0 || mouse.button >= 192 ||
        (mouse.modifiers & ~detail::mouse_modifier_mask) != 0 || mouse.x == 0 || mouse.y == 0 ||
        (mouse.motion ? mouse.pressed != (mouse.button != 3) : mouse.button == 3)) {
        return Error{3, "invalid SGR mouse event"};
    }
    const auto encoded = mouse.button | mouse.modifiers | (mouse.motion ? 32U : 0U);
    return "\x1B[<" + std::to_string(encoded) + ';' + std::to_string(mouse.x) +
           ';' + std::to_string(mouse.y) + (mouse.pressed || mouse.motion ? 'M' : 'm');
}

/** @brief Wrap pasted text in xterm's bracketed-paste delimiters. */
[[nodiscard]] inline auto encode_seq(const Paste& paste) -> Result<std::string> {
    if (paste.text.find(detail::paste_end) != std::string::npos) {
        return Error{1, "paste contains its terminator"};
    }
    return std::string{detail::paste_start} + paste.text + std::string{detail::paste_end};
}

}  // namespace ttytk::input
