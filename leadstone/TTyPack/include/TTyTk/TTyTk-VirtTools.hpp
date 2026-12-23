#pragma once

#include <TTyTk/TTyTk-Core.hpp>
#include <TTyTk/TTyTk-Automaton.hpp>
#include <TTyTk/TTyTk-CellBuffer.hpp>
#include <TTyTk/TTyTk-TermMode.hpp>
#include <TTyTk/TTyTk-Tabstops.hpp>
#include <TTyTk/TTyTk-Encoding.hpp>
#include <TTyTk/TTyTk-Grampheme.hpp>
#include <array>
#include <functional>

#include <algorithm>
#include <charconv>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ttytk {

/** Headless terminal screen for replaying application output. */
class VirtualTerm {
public:
    explicit VirtualTerm(const std::size_t rows = 24, const std::size_t columns = 80)
        : screen_(rows, columns), rows_(rows), columns_(columns), bottom_(rows), tabs_(columns) {
        defaults();
    }

    /** Apply terminal output bytes, retaining parser and UTF-8 state across chunks. */
    inline void input(const std::string_view bytes) {
        sync_geometry();
        // Bind to the current object, including after a copy or move mid-stream.
        parser_.on_print = [this](const std::string_view text) { put_text(text); };
        parser_.on_control = [this](const unsigned char control) { execute(control); };
        parser_.on_escape = [this](const std::string_view escape) { dispatch_escape(escape); };
        parser_.on_csi = [this](const std::string_view csi) { dispatch_csi(csi); };
        parser_.on_osc = [this](std::string_view value) { flush_partial(); if (on_osc_) on_osc_(value); };
        parser_.on_dcs = [this](std::string_view value) {
            flush_partial();
            if (value.starts_with("$q")) {
                const auto query = value.substr(2);
                std::string status;
                if (query == "r") status = std::to_string(top_ + 1) + ";" + std::to_string(bottom_) + "r";
                else if (query == " q") status = std::to_string(cursor_style_) + " q";
                else if (query == "m") {
                    status = "0";
                    for (unsigned i = 0; i < 9; ++i)
                        if (rendition_.attributes & (1U << i)) status += ";" + std::to_string(i + 1);
                    const auto fg = rendition_.foreground, bg = rendition_.background;
                    const auto rgb = [](color::Rgb c) {
                        return std::to_string(c.red) + ";" + std::to_string(c.green) + ";" + std::to_string(c.blue);
                    };
                    status += ";38;2;" + rgb(fg) + ";48;2;" + rgb(bg) + "m";
                }
                respond(status.empty() ? "\x1bP0$r\x1b\\" : "\x1bP1$r" + status + "\x1b\\");
            }
            if (on_dcs_) on_dcs_(value);
        };
        // Feed owned bytes: a caller may pass a view into the transcript.
        const std::string owned(bytes);
        if (transcript_limit_) {
            if (owned.size() >= transcript_limit_) output_ = owned.substr(owned.size() - transcript_limit_);
            else {
                if (owned.size() > transcript_limit_ - output_.size())
                    output_.erase(0, owned.size() - (transcript_limit_ - output_.size()));
                output_ += owned;
            }
        }
        parser_.feed(owned);
    }

    /** Raw input transcript, not a response stream for device queries. */
    [[nodiscard]] inline auto output() const noexcept -> std::string_view { return output_; }
    [[nodiscard]] inline auto screen() noexcept -> CellBuffer& { return screen_; }
    [[nodiscard]] inline auto screen() const noexcept -> const CellBuffer& { return screen_; }

    void reset() { parser_.reset(); partial_.clear(); reset_state(); }
    void transcript_limit(std::size_t bytes) {
        transcript_limit_ = bytes;
        if (output_.size() > bytes) output_.erase(0, output_.size() - bytes);
    }
    [[nodiscard]] auto cursor_row() const noexcept -> std::size_t { return cursor_.row; }
    [[nodiscard]] auto cursor_column() const noexcept -> std::size_t { return cursor_.column; }
    [[nodiscard]] auto modes() const noexcept -> const TermMode& { return modes_; }
    [[nodiscard]] auto cursor_style() const noexcept -> unsigned { return cursor_style_; }
    [[nodiscard]] auto application_keypad() const noexcept -> bool { return keypad_; }
    [[nodiscard]] auto alternate_screen() const noexcept -> bool { return primary_.has_value(); }
    void on_response(std::function<void(std::string_view)> callback) { response_ = std::move(callback); }
    void on_osc(std::function<void(std::string_view)> callback) { on_osc_ = std::move(callback); }
    void on_dcs(std::function<void(std::string_view)> callback) { on_dcs_ = std::move(callback); }
    void on_scrollback(std::function<void(std::string)> callback) { scrollback_ = std::move(callback); }
    void on_clear_history(std::function<void()> callback) { clear_history_ = std::move(callback); }
    void on_bell(std::function<void()> callback) { bell_ = std::move(callback); }

private:
    struct Position {
        std::size_t row{}, column{};
    };

    struct Cursor {
        Position position{};
        Cell rendition{};
        bool origin{}, wrap{}, pending{};
        std::array<char, 4> charset{'B', 'B', 'B', 'B'};
        unsigned gl{};
    };

    [[nodiscard]] inline auto ready() const noexcept -> bool { return rows_ != 0 && columns_ != 0; }
    [[nodiscard]] static auto last(const std::size_t extent) noexcept -> std::size_t {
        return extent == 0 ? 0 : extent - 1;
    }

    inline void sync_geometry() {
        if (rows_ == screen_.rows() && columns_ == screen_.columns()) return;
        rows_ = screen_.rows();
        columns_ = screen_.columns();
        top_ = 0;
        bottom_ = rows_;
        tabs_.resize(columns_);
        if (primary_) primary_->resize(rows_, columns_);
        move(cursor_.row, cursor_.column);
    }

    inline void move(const std::size_t row, const std::size_t column) {
        cursor_ = {std::min(row, last(rows_)), std::min(column, last(columns_))};
        wrap_pending_ = false;
        previous_.reset();
    }

    auto capture() const -> Cursor {
        return {cursor_, rendition_, origin_, modes_.test(Mode::AutoWrap), wrap_pending_, charset_, gl_};
    }
    void apply(const Cursor& saved) {
        origin_ = saved.origin;
        set_mode(6, true, saved.origin);
        set_mode(7, true, saved.wrap);
        rendition_ = saved.rendition;
        charset_ = saved.charset; gl_ = saved.gl;
        move(saved.position.row, saved.position.column);
        wrap_pending_ = saved.pending && cursor_.column == last(columns_);
    }
    inline void save() { saved_ = capture(); }
    inline void restore() { if (saved_) apply(*saved_); }
    void set_mode(unsigned id, bool dec, bool enabled) {
        if (enabled) modes_.set(id, dec); else modes_.reset(id, dec);
    }
    void defaults() {
        modes_ = {};
        modes_.set(Mode::AutoWrap); modes_.set(Mode::CursorVisible);
        modes_.set(AnsiMode::SendReceive);
        origin_ = newline_ = keypad_ = false;
        charset_ = {'B', 'B', 'B', 'B'}; gl_ = 0; single_shift_.reset();
        cursor_style_ = 0; rendition_ = {}; last_printed_.clear();
    }
    void reset_state() {
        alternate(false);
        screen_.clear(); saved_.reset(); defaults(); tabs_.reset();
        top_ = 0; bottom_ = rows_; move(0, 0);
        if (clear_history_) clear_history_();
    }
    void soft_reset() {
        const bool alt47 = modes_.test(47, true), alt1047 = modes_.test(1047, true), alt1049 = modes_.test(1049, true);
        defaults(); saved_.reset(); top_ = 0; bottom_ = rows_;
        if (primary_) { set_mode(47, true, alt47); set_mode(1047, true, alt1047); set_mode(1049, true, alt1049); }
        wrap_pending_ = false; previous_.reset();
    }
    void respond(std::string bytes) { if (response_) response_(bytes); }
    void tab(bool forward, std::size_t count) {
        auto col = cursor_.column;
        for (std::size_t i = 0; i < std::min(count, columns_); ++i) {
            const auto next = forward ? tabs_.next(col) : tabs_.prev(col);
            if (next == col) break;
            col = next;
        }
        move(cursor_.row, col);
    }

    inline void scroll(const std::size_t top, const std::size_t bottom,
                       const std::size_t count, const bool up) {
        if (top >= bottom) return;
        const auto shift = std::min({count, bottom - top, static_cast<std::size_t>(INT_MAX)});
        if (up && top == 0 && !primary_ && scrollback_) {
            for (std::size_t row = 0; row < shift; ++row) {
                std::string line;
                for (std::size_t col = 0; col < columns_; ++col) {
                    const auto& cell = screen_.at(row, col);
                    if (!cell.continuation) line += cell.grapheme;
                }
                scrollback_(std::move(line));
            }
        }
        screen_.scroll(top, bottom, up ? static_cast<int>(shift) : -static_cast<int>(shift));
        for (std::size_t row = up ? bottom - shift : top; row < (up ? bottom : top + shift); ++row)
            erase_line(row, 0, columns_);
    }

    inline void index(const bool reverse = false) {
        if (!ready()) return;
        if (!reverse && cursor_.row == last(bottom_)) scroll(top_, bottom_, 1, true);
        else if (reverse && cursor_.row == top_) scroll(top_, bottom_, 1, false);
        else if (reverse && cursor_.row > 0) --cursor_.row;
        else if (!reverse && cursor_.row < last(rows_)) ++cursor_.row;
        move(cursor_.row, cursor_.column);
    }

    inline void execute(const unsigned char control) {
        flush_partial();
        if (control == 7) { if (bell_) bell_(); return; }
        if (control == 0x0E || control == 0x0F) { gl_ = control == 0x0E ? 1 : 0; return; }
        if (control == 0x8E || control == 0x8F) { single_shift_ = control == 0x8E ? 2 : 3; return; }
        if (control == 0x88) { tabs_.set(cursor_.column); return; }
        if (!ready()) return;
        // VT100 C0 controls and their xterm C1 counterparts.
        switch (control) {
        case '\b': move(cursor_.row, cursor_.column == 0 ? 0 : cursor_.column - 1); break;
        case '\t': tab(true, 1); break;
        case '\r': move(cursor_.row, 0); break;
        case '\n': case '\v': case '\f':
            if (newline_) move(cursor_.row, 0);
            index();
            break;
        case 0x84: index(); break;
        case 0x85: move(cursor_.row, 0); index(); break;
        case 0x8D: index(true); break;
        default: break;
        }
    }

    inline void dispatch_escape(const std::string_view sequence) {
        flush_partial();
        if (sequence == "D") index();
        else if (sequence == "E") { move(cursor_.row, 0); index(); }
        else if (sequence == "M") index(true);
        else if (sequence == "7") save();
        else if (sequence == "8") restore();
        else if (sequence == "c") reset_state();
        else if (sequence == "H") tabs_.set(cursor_.column);
        else if (sequence == "=") keypad_ = true;
        else if (sequence == ">") keypad_ = false;
        else if (sequence == "N" || sequence == "O") single_shift_ = sequence == "N" ? 2 : 3;
        else if (sequence == "n" || sequence == "o") gl_ = sequence == "n" ? 2 : 3;
        else if (sequence == "Z") respond("\x1b[?1;2c");
        else if (sequence == "#8") {
            Cell cell; cell.grapheme = "E";
            for (std::size_t r = 0; r < rows_; ++r)
                for (std::size_t c = 0; c < columns_; ++c) screen_.put(r, c, cell);
            move(0, 0);
        } else if (sequence.size() == 2 && sequence[0] >= '(' && sequence[0] <= '+' &&
                   (sequence[1] == '0' || sequence[1] == 'B' || sequence[1] == 'A')) {
            charset_[static_cast<unsigned>(sequence[0] - '(')] = sequence[1];
        }
    }

    inline void erase_line(const std::size_t row, const std::size_t first, const std::size_t end) {
        for (auto column = first; column < end; ++column)
            screen_.put(row, column, rendition_);
    }

    inline void erase_display(const unsigned mode) {
        if (mode == 3) { if (clear_history_) clear_history_(); return; }
        if (mode > 2) return;
        for (auto row = mode == 0 ? cursor_.row : 0; row < (mode == 1 ? cursor_.row + 1 : rows_); ++row) {
            const auto start = row == cursor_.row && mode == 0 ? cursor_.column : 0;
            const auto end = row == cursor_.row && mode == 1 ? cursor_.column + 1 : columns_;
            erase_line(row, start, end);
        }
    }

    inline void alternate(const bool enabled) {
        if (enabled && !primary_) {
            CellBuffer alternate_screen{rows_, columns_};
            primary_ = std::move(screen_);
            primary_cursor_ = capture();
            primary_saved_ = saved_;
            primary_top_ = top_; primary_bottom_ = bottom_;
            screen_ = std::move(alternate_screen);
            top_ = 0; bottom_ = rows_; saved_.reset();
            move(0, 0);
        } else if (!enabled && primary_) {
            primary_->resize(rows_, columns_);
            screen_ = std::move(*primary_);
            primary_.reset();
            top_ = primary_top_ < rows_ ? primary_top_ : 0;
            bottom_ = std::min(primary_bottom_, rows_);
            if (top_ >= bottom_) { top_ = 0; bottom_ = rows_; }
            saved_ = primary_saved_;
            apply(primary_cursor_);
        }
    }

    inline void sgr(const std::vector<unsigned>& parameters) {
        for (std::size_t index = 0; index < parameters.size(); ++index) {
            const auto parameter = parameters[index];
            if (parameter == 0) rendition_ = {};
            else if (parameter <= 9) rendition_.attributes |= 1U << (parameter - 1);
            else if (parameter == 22) rendition_.attributes &= ~3U;
            else if (parameter == 25) rendition_.attributes &= ~((1U << 4) | (1U << 5));
            else if (parameter == 23 || parameter == 24 || (parameter >= 27 && parameter <= 29))
                rendition_.attributes &= ~(1U << (parameter - 21));
            else if (parameter == 39) rendition_.foreground = Cell{}.foreground;
            else if (parameter == 49) rendition_.background = Cell{}.background;
            else if ((parameter >= 30 && parameter <= 37) || (parameter >= 40 && parameter <= 47) ||
                     (parameter >= 90 && parameter <= 97) || (parameter >= 100 && parameter <= 107)) {
                auto& target = (parameter / 10 == 3 || parameter / 10 == 9)
                                   ? rendition_.foreground : rendition_.background;
                const auto palette = parameter % 10 + (parameter >= 90 ? 8U : 0U);
                target = color::detail::palette_256(static_cast<std::uint8_t>(palette));
            } else if ((parameter == 38 || parameter == 48) && ++index < parameters.size()) {
                auto& target = parameter == 38 ? rendition_.foreground : rendition_.background;
                if (parameters[index] == 5) {
                    if (++index == parameters.size()) return;
                    if (parameters[index] <= 255)
                        target = color::detail::palette_256(static_cast<std::uint8_t>(parameters[index]));
                } else if (parameters[index] == 2) {
                    if (parameters.size() - index <= 3) return;
                    const auto red = parameters[++index];
                    const auto green = parameters[++index];
                    const auto blue = parameters[++index];
                    if (red <= 255 && green <= 255 && blue <= 255)
                        target = {static_cast<std::uint8_t>(red), static_cast<std::uint8_t>(green),
                                  static_cast<std::uint8_t>(blue)};
                }
            }
        }
    }

    static auto supported_mode(unsigned id, bool dec) -> bool {
        if (!dec) return id == 4 || id == 12 || id == 20;
        switch (id) {
        case 1: case 6: case 7: case 9: case 25: case 47: case 1000: case 1002:
        case 1003: case 1004: case 1005: case 1006: case 1015: case 1016:
        case 1047: case 1048: case 1049: case 2004: return true;
        default: return false;
        }
    }
    void shift(std::size_t count, bool insert) {
        const auto n = static_cast<int>(std::min({count, columns_ - cursor_.column, static_cast<std::size_t>(INT_MAX)}));
        screen_.shift_columns(cursor_.row, cursor_.column, insert ? n : -n, rendition_);
        previous_.reset(); wrap_pending_ = false;
    }

    inline void dispatch_csi(std::string_view sequence) {
        flush_partial();
        if (sequence.empty()) return;
        const auto final = sequence.back();
        sequence.remove_suffix(1);
        const bool dec = sequence.starts_with('?');
        const bool secondary = sequence.starts_with('>');
        if (dec || secondary) sequence.remove_prefix(1);
        if (final == 'p' && sequence == "!") { soft_reset(); return; }
        if (final == 'q' && sequence.ends_with(' ')) {
            sequence.remove_suffix(1);
            unsigned value{};
            const auto parsed = std::from_chars(sequence.data(), sequence.data() + sequence.size(), value);
            if (sequence.empty() || (parsed.ec == std::errc{} && parsed.ptr == sequence.data() + sequence.size() && value <= 6))
                cursor_style_ = value;
            return;
        }
        const bool mode_query = final == 'p' && sequence.ends_with('$');
        if (mode_query) sequence.remove_suffix(1);
        std::string normalized;
        if (final == 'm' && sequence.find(':') != std::string_view::npos) {
            // xterm permits colon subparameters for indexed/RGB colors.
            auto rest = sequence;
            while (true) {
                const auto end = rest.find(';');
                auto field = rest.substr(0, end);
                if (field.starts_with("38:") || field.starts_with("48:")) {
                    normalized += field.substr(0, 2);
                    field.remove_prefix(3);
                    if (field.starts_with("2::")) { normalized += ";2;"; field.remove_prefix(3); }
                    else if (field.starts_with("2:0:")) { normalized += ";2;"; field.remove_prefix(4); }
                    else normalized += ';';
                    for (auto ch : field) normalized += ch == ':' ? ';' : ch;
                } else if (field.find(':') == std::string_view::npos) normalized += field;
                else if (field.starts_with("4:")) normalized += field == "4:0" ? "24" : "4";
                else return;
                if (end == std::string_view::npos) break;
                normalized += ';'; rest.remove_prefix(end + 1);
            }
            sequence = normalized;
        }
        std::vector<unsigned> parameters;
        for (;;) {
            const auto separator = sequence.find(';');
            const auto part = sequence.substr(0, separator);
            unsigned value{};
            if (!part.empty()) {
                const auto parsed = std::from_chars(part.data(), part.data() + part.size(), value);
                if (parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size()) return;
            }
            parameters.push_back(value);
            if (separator == std::string_view::npos) break;
            sequence.remove_prefix(separator + 1);
        }
        if (mode_query) {
            for (const auto p : parameters) {
                const bool supported = supported_mode(p, dec);
                respond("\x1b[" + std::string(dec ? "?" : "") + std::to_string(p) + ";" +
                        std::to_string(supported ? (modes_.test(p, dec) ? 1 : 2) : 0) + "$y");
            }
            return;
        }
        if (final == 'c' && parameters[0] == 0 && !dec) {
            // Advertise the conservative VT100 identification, not unsupported graphics.
            respond(secondary ? "\x1b[>0;1;0c" : "\x1b[?1;2c"); return;
        }
        if (final == 'n') {
            if (!secondary && !dec && parameters[0] == 5) respond("\x1b[0n");
            else if (!secondary && parameters[0] == 6 && ready()) {
                const auto row = origin_ && cursor_.row >= top_ ? cursor_.row - top_ : cursor_.row;
                respond("\x1b[" + std::string(dec ? "?" : "") + std::to_string(row + 1) + ";" +
                        std::to_string(cursor_.column + 1) + "R");
            }
            return;
        }
        if (secondary) return;
        if (final == 'h' || final == 'l') {
            const bool enabled = final == 'h';
            for (const auto parameter : parameters) {
                if (!supported_mode(parameter, dec)) continue;
                set_mode(parameter, dec, enabled);
                if (!dec && parameter == 20) newline_ = enabled;
                else if (dec && parameter == 7) wrap_pending_ = false;
                else if (dec && parameter == 6) { origin_ = enabled; move(origin_ ? top_ : 0, 0); }
                else if (dec && parameter == 1048) { if (enabled) save(); else restore(); }
                else if (dec && (parameter == 47 || parameter == 1047 || parameter == 1049)) {
                    alternate(enabled);
                    for (const unsigned id : {47U, 1047U, 1049U})
                        set_mode(id, true, enabled && id == parameter);
                }
            }
            return;
        }
        if (dec || !ready()) return;
        const auto arg = [&](const std::size_t index, const std::size_t fallback = 1) {
            return index >= parameters.size() || parameters[index] == 0
                       ? fallback : static_cast<std::size_t>(parameters[index]);
        };
        const auto vertical_top = cursor_.row >= top_ ? top_ : 0;
        const auto vertical_last = cursor_.row < bottom_ ? last(bottom_) : last(rows_);
        const auto up = [&] { return cursor_.row - std::min(cursor_.row - vertical_top, arg(0)); };
        const auto down = [&] { return cursor_.row + std::min(vertical_last - cursor_.row, arg(0)); };
        const auto absolute_row = [&] {
            return origin_ ? top_ + std::min(arg(0) - 1, last(bottom_ - top_)) : arg(0) - 1;
        };
        // ECMA-48 cursor/erase/scroll controls and xterm's DECSTBM.
        switch (final) {
        case 'm': sgr(parameters); break;
        case 'A': move(up(), cursor_.column); break;
        case 'B': case 'e': move(down(), cursor_.column); break;
        case 'C': case 'a':
            move(cursor_.row, cursor_.column + std::min(last(columns_) - cursor_.column, arg(0)));
            break;
        case 'D': move(cursor_.row, cursor_.column - std::min(cursor_.column, arg(0))); break;
        case 'E': move(down(), 0); break;
        case 'F': move(up(), 0); break;
        case 'G': case '`': move(cursor_.row, arg(0) - 1); break;
        case 'd': move(absolute_row(), cursor_.column); break;
        case 'H': case 'f': move(absolute_row(), arg(1) - 1); break;
        case 'J': erase_display(parameters[0]); previous_.reset(); wrap_pending_ = false; break;
        case 'K':
            wrap_pending_ = false;
            if (parameters[0] <= 2)
                erase_line(cursor_.row, parameters[0] == 0 ? cursor_.column : 0,
                           parameters[0] == 1 ? cursor_.column + 1 : columns_);
            previous_.reset();
            break;
        case 'X':
            wrap_pending_ = false;
            erase_line(cursor_.row, cursor_.column,
                       cursor_.column + std::min(columns_ - cursor_.column, arg(0)));
            previous_.reset();
            break;
        case '@': shift(arg(0), true); break;
        case 'P': shift(arg(0), false); break;
        case 'I': tab(true, arg(0)); break;
        case 'Z': tab(false, arg(0)); break;
        case 'g':
            if (parameters[0] == 0) tabs_.clear(cursor_.column);
            else if (parameters[0] == 3) tabs_.clear_all();
            break;
        case 'b':
            if (!last_printed_.empty()) {
                const auto glyph = last_printed_;
                for (std::size_t i = 0; i < std::min<std::size_t>(arg(0), 1024 * 1024); ++i) put_scalar(glyph);
            }
            break;
        case 't':
            if (parameters[0] == 18)
                respond("\x1b[8;" + std::to_string(rows_) + ";" + std::to_string(columns_) + "t");
            break;
        case 'L': case 'M':
            if (cursor_.row >= top_ && cursor_.row < bottom_) {
                scroll(cursor_.row, bottom_, arg(0), final == 'M');
                move(cursor_.row, 0);
            }
            break;
        case 'S': case 'T':
            scroll(top_, bottom_, arg(0), final == 'S');
            previous_.reset();
            break;
        case 'r':
            if (const auto top = arg(0) - 1, bottom = arg(1, rows_);
                bottom <= rows_ && top < last(bottom)) {
                top_ = top;
                bottom_ = bottom;
                move(origin_ ? top_ : 0, 0);
            }
            break;
        case 's': save(); break;
        case 'u': restore(); break;
        default: break;
        }
    }

    inline void flush_partial() {
        if (partial_.empty()) return;
        partial_.clear();
        put_scalar("\xEF\xBF\xBD");
    }

    inline void put_text(const std::string_view text) {
        for (const auto character : text) {
            const auto byte = static_cast<unsigned char>(character);
            if (!partial_.empty() && (byte & 0xC0U) != 0x80U) flush_partial();
            if (partial_.empty()) {
                expected_ = byte >= 0xC2 && byte <= 0xDF ? 2 :
                            byte >= 0xE0 && byte <= 0xEF ? 3 :
                            byte >= 0xF0 && byte <= 0xF4 ? 4 : 1;
            }
            partial_ += character;
            if (partial_.size() == expected_) {
                put_scalar(utf8::validate(partial_) ? std::string_view{partial_} : "\xEF\xBF\xBD");
                partial_.clear();
            }
        }
    }

    inline void advance(const std::size_t width) {
        const auto end = cursor_.column + width;
        wrap_pending_ = end >= columns_ && modes_.test(Mode::AutoWrap);
        cursor_.column = std::min(end, last(columns_));
    }

    inline void put_scalar(std::string_view scalar) {
        if (!ready()) return;
        std::string mapped;
        const auto charset = charset_[single_shift_.value_or(gl_)];
        single_shift_.reset();
        if (scalar.size() == 1) {
            const char ch = scalar.front();
            if (charset == 'A' && ch == '#') mapped = "£";
            if (charset == '0' && ch >= '`' && ch <= '~') {
                constexpr std::array<std::string_view, 31> graphics{
                    "◆","▒","␉","␌","␍","␊","°","±","␤","␋","┘","┐","┌","└","┼",
                    "⎺","⎻","─","⎼","⎽","├","┤","┴","┬","│","≤","≥","π","≠","£","·"};
                mapped = graphics[static_cast<std::size_t>(ch - '`')];
            }
            if (!mapped.empty()) scalar = mapped;
        }
        if (previous_) {
            auto cell = screen_.at(previous_->row, previous_->column);
            const auto boundary = cell.grapheme.size();
            cell.grapheme += scalar;
            if (!cell.continuation && boundary != 0 && grapheme::next_break(cell.grapheme) > boundary) {
                const auto width = static_cast<std::size_t>(std::clamp(charwidth::of_grapheme(cell.grapheme), 1, 2));
                if (width <= columns_ - previous_->column) {
                    cursor_ = *previous_;
                    last_printed_ = cell.grapheme;
                    screen_.put(cursor_.row, cursor_.column, std::move(cell));
                    advance(width);
                    return;
                }
            }
        }
        const auto cell_width = charwidth::of_string(scalar);
        if (cell_width <= 0) return;
        const auto width = static_cast<std::size_t>(cell_width);
        if (width > columns_) return;
        if (wrap_pending_ || width > columns_ - cursor_.column) {
            if (!modes_.test(Mode::AutoWrap)) return;
            index();
            move(cursor_.row, 0);
        }
        if (modes_.test(AnsiMode::Insert)) shift(width, true);
        auto cell = rendition_;
        cell.grapheme = scalar;
        last_printed_ = cell.grapheme;
        screen_.put(cursor_.row, cursor_.column, std::move(cell));
        previous_ = cursor_;
        advance(width);
    }

    Automaton parser_{};
    CellBuffer screen_{};
    TermMode modes_{};
    std::string output_{};
    std::string partial_{};
    std::size_t expected_{};
    std::size_t rows_{}, columns_{}, top_{}, bottom_{};
    Position cursor_{};
    std::optional<Position> previous_{};
    std::optional<Cursor> saved_{};
    std::optional<CellBuffer> primary_{};
    Cursor primary_cursor_{};
    Cell rendition_{};
    bool wrap_pending_{};
    bool origin_{};
    bool newline_{};
    bool keypad_{};
    unsigned cursor_style_{}, gl_{};
    std::array<char, 4> charset_{'B', 'B', 'B', 'B'};
    std::optional<unsigned> single_shift_;
    Tabstops tabs_;
    std::string last_printed_;
    std::size_t transcript_limit_{1024 * 1024}, primary_top_{}, primary_bottom_{};
    std::optional<Cursor> primary_saved_;
    std::function<void(std::string_view)> response_, on_osc_, on_dcs_;
    std::function<void(std::string)> scrollback_;
    std::function<void()> clear_history_, bell_;
};

}  // namespace ttytk
