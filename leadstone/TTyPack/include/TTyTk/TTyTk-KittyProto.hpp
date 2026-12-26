#pragma once

#include <TTyTk/TTyTk-Core.hpp>
#include <TTyTk/TTyTk-EscapeCodes.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace ttytk::input {

/** @brief A decoded keyboard report with Kitty modifier bits and optional alternate keys. */
struct Key {
    char32_t codepoint{};
    unsigned modifiers{};
    /** @brief 1 for press, 2 for repeat, 3 for release. */
    unsigned event_type{1};
    std::optional<char32_t> shifted{};
    std::optional<char32_t> base_layout{};
    std::u32string text{};
};

}  // namespace ttytk::input

/** Kitty keyboard protocol, distinct from Kitty image transport in ImageProto.
 *  Reference: https://sw.kovidgoyal.net/kitty/keyboard-protocol/
 *  Builders return wire bytes; no terminal writes, mode changes, or blocking reads.
 */
namespace ttytk::kitty {

using Key = input::Key;
using Flags = std::uint32_t;
enum Enhancement : Flags {
    Disambiguate = 1, ReportEvents = 2, AlternateKeys = 4,
    AllKeys = 8, AssociatedText = 16
};
inline constexpr Flags all_enhancements = 31;

enum Modifier : unsigned {
    Shift = 1, Alt = 2, Ctrl = 4, Super = 8,
    Hyper = 16, Meta = 32, CapsLock = 64, NumLock = 128
};
enum EventType : unsigned { Press = 1, Repeat = 2, Release = 3 };

/** Normalized key identities including legacy functional keys. The latter
 *  are internal identifiers, not necessarily their CSI-u wire parameters.
 */
enum class KeyCode : char32_t {
    Escape = 27, Enter = 13, Tab = 9, Backspace = 127,
    Insert = 57348, Delete, Left, Right, Up, Down, PageUp, PageDown, Home, End,
    CapsLock = 57358, ScrollLock, NumLock, PrintScreen, Pause, Menu,
    F1 = 57364, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
    F13, F14, F15, F16, F17, F18, F19, F20, F21, F22, F23, F24,
    F25, F26, F27, F28, F29, F30, F31, F32, F33, F34, F35,
    Kp0 = 57399, Kp1, Kp2, Kp3, Kp4, Kp5, Kp6, Kp7, Kp8, Kp9,
    KpDecimal, KpDivide, KpMultiply, KpSubtract, KpAdd, KpEnter, KpEqual,
    KpSeparator, KpLeft, KpRight, KpUp, KpDown, KpPageUp, KpPageDown,
    KpHome, KpEnd, KpInsert, KpDelete, KpBegin,
    MediaPlay = 57428, MediaPause, MediaPlayPause, MediaReverse, MediaStop,
    MediaFastForward, MediaRewind, MediaTrackNext, MediaTrackPrevious,
    MediaRecord, LowerVolume, RaiseVolume, MuteVolume,
    LeftShift, LeftControl, LeftAlt, LeftSuper, LeftHyper, LeftMeta,
    RightShift, RightControl, RightAlt, RightSuper, RightHyper, RightMeta,
    IsoLevel3Shift, IsoLevel5Shift
};

[[nodiscard]] constexpr auto key_code(const KeyCode key) noexcept -> char32_t {
    return static_cast<char32_t>(key);
}

// Bound work on untrusted reports; callers framing with Automaton may have
// a smaller parser limit. This is a library limit, not a wire specification.
inline constexpr std::size_t max_sequence_size = 4096;

namespace detail {
[[nodiscard]] inline auto number(const std::string_view text, unsigned& value) -> bool {
    if (text.empty()) return false;
    const auto converted = std::from_chars(text.data(), text.data() + text.size(), value);
    return converted.ec == std::errc{} && converted.ptr == text.data() + text.size();
}

[[nodiscard]] inline auto take(std::string_view& text, const char delimiter) -> std::string_view {
    const auto separator = text.find(delimiter);
    const auto first = text.substr(0, separator);
    text = separator == std::string_view::npos ? std::string_view{} : text.substr(separator + 1);
    return first;
}

[[nodiscard]] inline auto scalar(const char32_t value) -> bool {
    return value <= 0x10FFFFU && !(value >= 0xD800U && value <= 0xDFFFU);
}

[[nodiscard]] inline auto codepoint(const std::string_view text, char32_t& value) -> bool {
    unsigned parsed{};
    if (!number(text, parsed) || !scalar(static_cast<char32_t>(parsed))) return false;
    value = static_cast<char32_t>(parsed);
    return true;
}

[[nodiscard]] inline auto text_codepoint(const char32_t value) -> bool {
    return scalar(value) && value >= 0x20U && !(value >= 0x7FU && value <= 0x9FU);
}

struct FunctionalKey {
    char32_t code;
    unsigned parameter;
    char final;
};

// Kitty's legacy functional wire forms. Private-use values are the normalized
// key identities exposed to applications regardless of the wire spelling.
inline constexpr std::array functional_keys{
    FunctionalKey{57348, 2, '~'}, FunctionalKey{57349, 3, '~'},
    FunctionalKey{57350, 1, 'D'}, FunctionalKey{57351, 1, 'C'},
    FunctionalKey{57352, 1, 'A'}, FunctionalKey{57353, 1, 'B'},
    FunctionalKey{57354, 5, '~'}, FunctionalKey{57355, 6, '~'},
    FunctionalKey{57356, 1, 'H'}, FunctionalKey{57357, 1, 'F'},
    FunctionalKey{57364, 1, 'P'}, FunctionalKey{57365, 1, 'Q'},
    FunctionalKey{57366, 13, '~'}, FunctionalKey{57367, 1, 'S'},
    FunctionalKey{57368, 15, '~'}, FunctionalKey{57369, 17, '~'},
    FunctionalKey{57370, 18, '~'}, FunctionalKey{57371, 19, '~'},
    FunctionalKey{57372, 20, '~'}, FunctionalKey{57373, 21, '~'},
    FunctionalKey{57374, 23, '~'}, FunctionalKey{57375, 24, '~'},
    FunctionalKey{57356, 7, '~'}, FunctionalKey{57357, 8, '~'},
    FunctionalKey{57364, 11, '~'}, FunctionalKey{57365, 12, '~'},
    FunctionalKey{57367, 14, '~'}, FunctionalKey{57363, 29, '~'},
    FunctionalKey{57427, 1, 'E'}, FunctionalKey{57427, 57427, '~'}
};

[[nodiscard]] inline auto decode_modifiers(std::string_view field, Key& key) -> bool {
    if (field.empty()) return true;
    const auto has_event = field.find(':') != std::string_view::npos;
    const auto modifier = take(field, ':');
    unsigned encoded = 1;
    if (!modifier.empty() && (!number(modifier, encoded) || encoded == 0)) return false;
    key.modifiers = encoded - 1;
    return !has_event ||
           (number(field, key.event_type) && key.event_type >= 1 && key.event_type <= 3);
}

[[nodiscard]] inline auto decode_unicode(std::string_view parameters) -> Result<Key> {
    const Error invalid{2, "invalid Kitty CSI-u sequence"};
    const auto fields = std::count(parameters.begin(), parameters.end(), ';');
    if (fields > 2) return invalid;
    auto keys = take(parameters, ';');
    const auto modifier_field = take(parameters, ';');
    Key key;
    if (keys.empty() || keys.ends_with(':')) return invalid;
    if (!codepoint(take(keys, ':'), key.codepoint)) return invalid;
    const bool has_base_layout = keys.find(':') != std::string_view::npos;
    const auto shifted = take(keys, ':');
    char32_t code{};
    if (!shifted.empty()) {
        if (!codepoint(shifted, code)) return invalid;
        key.shifted = code;
    }
    if (has_base_layout) {
        if (!codepoint(keys, code)) return invalid;
        key.base_layout = code;
    }
    if (!decode_modifiers(modifier_field, key)) return invalid;
    if (!parameters.empty()) {
        if (parameters.back() == ':') return invalid;
        do {
            if (!codepoint(take(parameters, ':'), code) || !text_codepoint(code)) return invalid;
            key.text.push_back(code);
        } while (!parameters.empty());
    }
    return key;
}

[[nodiscard]] inline auto decode_functional(std::string_view parameters,
                                             const char final) -> Result<Key> {
    if (parameters.empty() && final == 'Z') return Key{U'\t', 1};
    unsigned number_field = 1;
    Key key;
    if (!parameters.empty()) {
        const bool has_modifiers = parameters.find(';') != std::string_view::npos;
        const auto first = take(parameters, ';');
        if ((!first.empty() ? !number(first, number_field) : final == '~') ||
            (has_modifiers && !decode_modifiers(parameters, key))) {
            return Error{2, "invalid functional key sequence"};
        }
    } else if (final == '~') {
        return Error{2, "missing functional key number"};
    }
    for (const auto& entry : functional_keys) {
        if (entry.parameter == number_field && entry.final == final) {
            key.codepoint = entry.code;
            return key;
        }
    }
    return Error{1, "unsupported input sequence"};
}

}  // namespace detail

/** Decode a complete keyboard CSI body as delivered by Automaton::on_csi.
 *  Never interprets mode replies, cursor-position reports or mouse reports as keys.
 */
[[nodiscard]] inline auto decode_csi_body(const std::string_view body) -> Result<Key> {
    if (body.empty() || body.size() > max_sequence_size - 2)
        return Error{2, "invalid Kitty CSI body length"};
    const auto parameters = body.substr(0, body.size() - 1);
    if (body.back() == 'u') return detail::decode_unicode(parameters);
    return detail::decode_functional(parameters, body.back());
}

/** Decode one complete keyboard report (including compatibility forms).
 *  Raw text must be exactly one Unicode scalar. Bare ESC is accepted only
 *  when the caller has framed it as a complete key, not as a partial CSI.
 */
[[nodiscard]] inline auto decode_key(const std::string_view sequence) -> Result<Key> {
    if (sequence.size() > max_sequence_size) return Error{2, "Kitty key report too long"};
    if (sequence.size() == 1) {
        switch (sequence.front()) {
        case '\t': case '\r': case '\x1B': case '\x7F':
            return Key{static_cast<char32_t>(sequence.front())};
        case '\b': return Key{U'\x7F'};
        default: break;
        }
    }
    const auto scalar = ttytk::detail::decode_utf8_scalar(sequence, 0);
    if (scalar.valid && scalar.length == sequence.size() && detail::text_codepoint(scalar.value))
        return Key{scalar.value};
    if (sequence.size() == 3 && sequence.starts_with("\x1BO")) {
        if (sequence.back() == 'R') return Key{key_code(KeyCode::F3)};
        if (std::string_view{"ABCDEFHPQS"}.find(sequence.back()) == std::string_view::npos)
            return Error{1, "unsupported SS3 key"};
        return detail::decode_functional({}, sequence.back());
    }
    if (sequence.starts_with(esc::csi)) return decode_csi_body(sequence.substr(2));
    if (sequence.starts_with('\x9B')) return decode_csi_body(sequence.substr(1));
    return Error{1, "unsupported keyboard sequence"};
}

enum class FunctionalForm { LegacyCompatible, EnhancedCsi };

/** @brief Encode a key report using CSI-u or a functional-key form.
 *  LegacyCompatible preserves the original InputProto F1/F2/F4 SS3 spelling.
 *  EnhancedCsi emits CSI functional forms even for unmodified key presses.
 *  This is a report codec, not a keyboard-layout or enhancement-policy engine.
 */
[[nodiscard]] inline auto encode_key(const Key& key,
                                     const FunctionalForm form = FunctionalForm::LegacyCompatible) -> Result<std::string> {
    if (key.text.size() > max_sequence_size / 2 || !detail::scalar(key.codepoint) ||
        (key.shifted && !detail::scalar(*key.shifted)) ||
        (key.base_layout && !detail::scalar(*key.base_layout)) ||
        key.modifiers == std::numeric_limits<unsigned>::max() || key.event_type < 1 ||
        key.event_type > 3) {
        return Error{2, "invalid CSI u key"};
    }
    if (!key.shifted && !key.base_layout && key.text.empty()) {
        for (const auto& entry : detail::functional_keys) {
            if (entry.code != key.codepoint) continue;
            std::string result{"\x1B["};
            if (form == FunctionalForm::LegacyCompatible && key.modifiers == 0 && key.event_type == 1 &&
                (entry.final == 'P' || entry.final == 'Q' || entry.final == 'S')) {
                return std::string{"\x1BO"} + entry.final;
            }
            if (entry.final == '~' || key.modifiers != 0 || key.event_type != 1) {
                result += std::to_string(entry.parameter);
                if (key.modifiers != 0 || key.event_type != 1) {
                    result += ';' + std::to_string(key.modifiers + 1);
                    if (key.event_type != 1) result += ':' + std::to_string(key.event_type);
                }
            }
            return result + entry.final;
        }
    }
    std::string result = "\x1B[" + std::to_string(static_cast<unsigned>(key.codepoint));
    if (key.shifted || key.base_layout) {
        result += ':';
        if (key.shifted) result += std::to_string(static_cast<unsigned>(*key.shifted));
        if (key.base_layout) result += ':' + std::to_string(static_cast<unsigned>(*key.base_layout));
    }
    if (key.modifiers != 0 || key.event_type != 1 || !key.text.empty()) {
        result += ';' + std::to_string(key.modifiers + 1);
        if (key.event_type != 1) result += ':' + std::to_string(key.event_type);
    }
    if (!key.text.empty()) {
        result += ';';
        bool first = true;
        for (const auto code : key.text) {
            if (!detail::text_codepoint(code)) return Error{2, "invalid CSI u text"};
            if (!first) result += ':';
            result += std::to_string(static_cast<unsigned>(code));
            first = false;
        }
    }
    result += 'u';
    if (result.size() > max_sequence_size) return Error{2, "Kitty key report too long"};
    return result;
}

/** Mode-control messages are application-to-terminal, replies the reverse. */
enum class ModeOperation : unsigned { Replace = 1, Enable = 2, Disable = 3 };
enum class CommandKind { Query, Set, Push, Pop };
struct ModeCommand {
    CommandKind kind{CommandKind::Query};
    Flags flags{};
    ModeOperation operation{ModeOperation::Replace};
    std::uint32_t count{1};
    friend auto operator==(const ModeCommand&, const ModeCommand&) -> bool = default;
};

namespace detail {
[[nodiscard]] inline auto uint32(const std::string_view text, std::uint32_t& value) -> bool {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

[[nodiscard]] inline auto csi_body(std::string_view wire) -> std::string_view {
    if (wire.starts_with(esc::csi)) return wire.substr(2);
    if (wire.starts_with('\x9B')) return wire.substr(1);
    return {};
}
}  // namespace detail

[[nodiscard]] inline auto query_flags() noexcept -> std::string_view { return "\x1B[?u"; }

/** Push a configuration onto the active screen's terminal-owned stack. */
[[nodiscard]] inline auto push_flags(const Flags flags = 0) -> std::string {
    return std::string{esc::csi} + '>' + std::to_string(flags) + 'u';
}

/** Pop one or more modes. Zero is rejected rather than sent. */
[[nodiscard]] inline auto pop_flags(const std::uint32_t count = 1) -> Result<std::string> {
    if (count == 0) return Error{2, "Kitty pop count must be positive"};
    if (count == 1) return std::string{"\x1B[<u"};
    return std::string{esc::csi} + '<' + std::to_string(count) + 'u';
}

/** Unknown flag bits are preserved for interoperability with future versions. */
[[nodiscard]] inline auto set_flags(const Flags flags,
                                    const ModeOperation op = ModeOperation::Replace)
    -> Result<std::string> {
    const auto mode = static_cast<unsigned>(op);
    if (mode < 1 || mode > 3) return Error{2, "invalid Kitty mode operation"};
    return std::string{esc::csi} + '=' + std::to_string(flags) + ';' +
           std::to_string(mode) + 'u';
}

[[nodiscard]] inline auto encode_mode_command(const ModeCommand& command)
    -> Result<std::string> {
    switch (command.kind) {
    case CommandKind::Query: return std::string{query_flags()};
    case CommandKind::Set: return set_flags(command.flags, command.operation);
    case CommandKind::Push: return push_flags(command.flags);
    case CommandKind::Pop: return pop_flags(command.count);
    }
    return Error{2, "unknown Kitty mode command"};
}

/** Parse an application-to-terminal CSI body; empty optional fields use
 *  documented defaults. A query reply is deliberately not a mode command.
 */
[[nodiscard]] inline auto decode_mode_body(std::string_view body) -> Result<ModeCommand> {
    const Error invalid{2, "invalid Kitty mode command"};
    if (body.size() < 2 || body.size() > max_sequence_size - 2 || body.back() != 'u')
        return invalid;
    body.remove_suffix(1);
    const auto lead = body.front();
    body.remove_prefix(1);
    ModeCommand command;
    switch (lead) {
    case '?':
        if (!body.empty()) return invalid;
        break;
    case '>':
        command.kind = CommandKind::Push;
        if (!body.empty() && !detail::uint32(body, command.flags)) return invalid;
        break;
    case '<':
        command.kind = CommandKind::Pop;
        if ((!body.empty() && !detail::uint32(body, command.count)) || !command.count)
            return invalid;
        break;
    case '=': {
        command.kind = CommandKind::Set;
        const auto flags = detail::take(body, ';');
        if (!detail::uint32(flags, command.flags)) return invalid;
        std::uint32_t mode = 1;
        if (!body.empty() && !detail::uint32(body, mode)) return invalid;
        if (mode < 1 || mode > 3) return invalid;
        command.operation = static_cast<ModeOperation>(mode);
        break;
    }
    default: return invalid;
    }
    return command;
}

[[nodiscard]] inline auto decode_mode_command(const std::string_view wire) -> Result<ModeCommand> {
    return decode_mode_body(detail::csi_body(wire));
}

[[nodiscard]] inline auto flags_reply(const Flags flags) -> std::string {
    return std::string{esc::csi} + '?' + std::to_string(flags) + 'u';
}

[[nodiscard]] inline auto decode_flags_body(const std::string_view body) -> Result<Flags> {
    Flags flags{};
    if (body.size() < 3 || body.size() > max_sequence_size - 2 ||
        body.front() != '?' || body.back() != 'u' ||
        !detail::uint32(body.substr(1, body.size() - 2), flags))
        return Error{2, "invalid Kitty flags reply"};
    return flags;
}

[[nodiscard]] inline auto decode_flags_reply(const std::string_view wire) -> Result<Flags> {
    return decode_flags_body(detail::csi_body(wire));
}

/** Send the keyboard query before primary DA to distinguish a terminal
 *  without support from one reporting a zero enhancement mask.
 */
[[nodiscard]] inline auto probe_request() noexcept -> std::string_view {
    return "\x1B[?u\x1B[c";
}

enum class Support { Pending, Supported, Unsupported };

/** One-shot ordered capability probe. Feed complete CSI bodies from Automaton.
 *  The caller owns transport, timeout and query correlation. Timeout leaves
 *  Pending (silence is not a negative capability response). Use a new Probe
 *  or reset() for a new query; do not interleave unrelated primary DA probes.
 */
class Probe {
public:
    [[nodiscard]] auto support() const noexcept -> Support { return support_; }
    [[nodiscard]] auto flags() const noexcept -> std::optional<Flags> { return flags_; }
    void reset() noexcept { support_ = Support::Pending; flags_.reset(); }

    // True means a recognized reply was consumed by this probe.
    [[nodiscard]] auto observe_csi(std::string_view body) -> bool {
        if (support_ != Support::Pending) return false;
        if (const auto reply = decode_flags_body(body); reply) {
            flags_ = reply.value();
            support_ = Support::Supported;
            return true;
        }
        if (body.size() < 3 || body.size() > max_sequence_size - 2 ||
            body.front() != '?' || body.back() != 'c') return false;
        body.remove_prefix(1);
        body.remove_suffix(1);
        for (;;) {
            std::uint32_t attribute{};
            const bool more = body.find(';') != std::string_view::npos;
            if (!detail::uint32(detail::take(body, ';'), attribute)) return false;
            if (!more) break;
        }
        support_ = Support::Unsupported;
        return true;
    }

    [[nodiscard]] auto observe(const std::string_view wire) -> bool {
        return observe_csi(detail::csi_body(wire));
    }
private:
    Support support_{Support::Pending};
    std::optional<Flags> flags_{};
};

}  // namespace ttytk::kitty
