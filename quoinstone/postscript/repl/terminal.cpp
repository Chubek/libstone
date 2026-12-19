#include "model.hpp"

#include <TTyTk/TTyTk-Encoding.hpp>
#include <TTyTk/TTyTk-InputProto.hpp>
#include <TTyTk/TTyTk-Renderer.hpp>
#include <TTyTk/TTyTk-Winsize.hpp>
#include <TTyUtils/TTyUtils-Completion.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <iostream>
#include <poll.h>
#include <termios.h>
#include <unistd.h>

namespace quoinstone::postscript {
namespace repl {
namespace {

using ttytk::color::Rgb;
using ttytk::input::Key;
using ttytk::input::Paste;
using ttytk::input::Event;

constexpr Rgb ink{232, 224, 206};
constexpr Rgb dim{163, 159, 150};
constexpr Rgb canvas{27, 29, 34};
constexpr Rgb well{37, 40, 47};
constexpr Rgb rule{66, 73, 84};
constexpr Rgb copper{255, 188, 118};
constexpr Rgb blue{158, 197, 250};
constexpr Rgb mint{161, 220, 187};
constexpr Rgb red{255, 157, 151};
constexpr Rgb paper{249, 246, 238};
constexpr auto bold = static_cast<std::uint32_t>(ttytk::CellAttribute::Bold);

volatile std::sig_atomic_t exit_signal = 0;
void stop_signal(int signal) { exit_signal = signal; }

class Terminal {
public:
    Terminal() {
        if (::tcgetattr(STDIN_FILENO, &saved_) != 0) return;
        auto raw = saved_;
        ::cfmakeraw(&raw);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;

        exit_signal = 0;
        struct sigaction action {};
        action.sa_handler = stop_signal;
        ::sigemptyset(&action.sa_mask);
        for (const auto signal : signals_) {
            if (::sigaction(signal, &action, &previous_[installed_]) != 0) return;
            ++installed_;
        }
        active_ = ::tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
    }

    ~Terminal() {
        if (active_) {
            ttytk::TermMode modes;
            ttytk::Renderer restore;
            // Mode changes are emitted even for a frame with no cells.
            restore.set_terminal_state(modes);
            try {
                restore.render({}, std::cout);
                restore.flush(std::cout);
            } catch (...) {} // Always restore termios even if the TTY vanished.
            while (::tcsetattr(STDIN_FILENO, TCSANOW, &saved_) < 0 && errno == EINTR) {}
        }
        while (installed_ > 0) {
            --installed_;
            ::sigaction(signals_[installed_], &previous_[installed_], nullptr);
        }
    }

    bool active() const { return active_; }

private:
    static constexpr std::array signals_{SIGINT, SIGTERM, SIGHUP};
    std::array<struct sigaction, signals_.size()> previous_{};
    std::size_t installed_ = 0;
    struct termios saved_ {};
    bool active_ = false;
};

// Frame fragmented terminal input, leaving key/paste interpretation to TTyPack.
class Input {
public:
    template<typename Handle>
    void feed(std::string_view bytes, Handle&& handle) {
        pending_ += bytes;
        while (!pending_.empty()) {
            if (pasting_ || pending_.starts_with(paste_start)) {
                if (!pasting_) {
                    pending_.erase(0, paste_start.size());
                    pasting_ = true;
                }
                const auto end = pending_.find(paste_end);
                if (end == std::string::npos) {
                    if (pending_.size() > input_limit + paste_end.size()) {
                        oversized_ = true;
                        pending_.erase(0, pending_.size() - (paste_end.size() - 1));
                    }
                    return;
                }
                if (oversized_ || end > input_limit) handle(Paste{});
                else handle(Paste{pending_.substr(0, end)});
                pending_.erase(0, end + paste_end.size());
                pasting_ = oversized_ = false;
                continue;
            }

            const auto first = static_cast<unsigned char>(pending_[0]);
            if (first == 27) {
                if (pending_.size() == 1) return;
                const auto introducer = pending_[1];
                if (introducer != '[' && introducer != 'O') {
                    pending_.erase(0, 1);
                    continue;
                }
                const auto final = pending_.find_first_of(
                    "@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~", 2);
                if (final == std::string::npos && pending_.size() <= 64) return;
                const auto count = final == std::string::npos ? pending_.size() : final + 1;
                if (count <= 64) {
                    if (const auto decoded = ttytk::input::decode_seq(std::string_view(pending_).substr(0, count)))
                        handle(decoded.value());
                }
                pending_.erase(0, count);
            } else if (first < 32 || first == 127) {
                if (first == 8 || first == 127) handle(Key{127});
                else if (first == 10 || first == 13) handle(Key{13});
                else if (first == 9) handle(Key{9});
                else if (first >= 1 && first <= 26) handle(Key{U'a' + first - 1U, 4});
                pending_.erase(0, 1);
            } else {
                const auto scalar = ttytk::detail::decode_utf8_scalar(pending_, 0);
                const auto expected = first >= 0xc2 && first <= 0xf4 ?
                    (first < 0xe0 ? 2U : first < 0xf0 ? 3U : 4U) : 1U;
                if (!scalar.valid && scalar.length < expected && scalar.length == pending_.size()) return;
                if (scalar.value >= 32 && (scalar.value < 127 || scalar.value > 159))
                    handle(Key{scalar.value});
                pending_.erase(0, scalar.length);
            }
        }
    }

private:
    static constexpr std::string_view paste_start = "\x1b[200~";
    static constexpr std::string_view paste_end = "\x1b[201~";
    std::string pending_;
    bool pasting_ = false, oversized_ = false;
};

std::size_t previous_grapheme(std::string_view text, std::size_t offset) {
    std::size_t previous = 0;
    for (std::size_t at = 0; at < offset; at = ttytk::grapheme::next_break(text, at))
        previous = at;
    return previous;
}

void normalize_cursor(Tab& tab) {
    std::size_t edge = 0;
    while (edge < tab.cursor) edge = ttytk::grapheme::next_break(tab.draft, edge);
    tab.cursor = edge;
}

class Editor {
public:
    explicit Editor(Workspace& workspace) : workspace_(workspace) {}

    void handle(const Event& event) {
        if (workspace_.quit) return;
        if (const auto* paste = std::get_if<Paste>(&event)) {
            if (paste->text.empty()) {
                tips = "Empty paste or paste exceeds 64 KiB.";
                return;
            }
            tips.clear();
            std::string text;
            const auto scalars = ttytk::utf8::decode(paste->text);
            for (std::size_t i = 0; i < scalars.size(); ++i) {
                const auto c = scalars[i];
                if (c == '\r') {
                    text += '\n';
                    if (i + 1 < scalars.size() && scalars[i + 1] == '\n') ++i;
                } else if (c == '\n' || c == '\t' || (c >= 32 && (c < 127 || c > 159))) {
                    text += ttytk::utf8::encode(c);
                }
            }
            insert(text);
            return;
        }
        const auto* key = std::get_if<Key>(&event);
        if (!key || key->event_type == 3) return;
        auto& tab = workspace_.active();
        tips.clear();

        if (key->modifiers == 4) {
            switch (key->codepoint) {
            case 13: workspace_.submit(); return;
            case 'c': tab.draft.clear(); tab.cursor = 0; return;
            case 'd':
                if (tab.draft.empty()) workspace_.quit = true;
                else erase_next(tab);
                return;
            case 'q': workspace_.quit = true; return;
            case 'l': tab.transcript.clear(); tab.scroll = 0; return;
            default: return;
            }
        }
        if (key->modifiers == 1 && key->codepoint == 13) {
            insert("\n");
            return;
        }
        if (key->modifiers & ~1U) return;
        switch (key->codepoint) {
        case 9: complete(tab); break;
        case 13:
            if (!analyze(tab.draft).incomplete) workspace_.submit();
            else insert("\n");
            break;
        case 127:
            if (tab.cursor != 0) {
                const auto begin = previous_grapheme(tab.draft, tab.cursor);
                tab.draft.erase(begin, tab.cursor - begin);
                tab.cursor = begin;
                normalize_cursor(tab);
            }
            break;
        case 57349: erase_next(tab); break; // Delete
        case 57350: tab.cursor = previous_grapheme(tab.draft, tab.cursor); break;
        case 57351: tab.cursor = ttytk::grapheme::next_break(tab.draft, tab.cursor); break;
        case 57352: tab.recall(true); break;
        case 57353: tab.recall(false); break;
        case 57354: tab.scroll = std::min(scroll_limit, tab.scroll + 8); break;
        case 57355: tab.scroll -= std::min(tab.scroll, std::size_t{8}); break;
        case 57356: tab.cursor = 0; break;
        case 57357: tab.cursor = tab.draft.size(); break;
        case 57364: tips = "Try {!help}, {!tab:\"name\"}, or {!quit}"; break;
        case 57365: workspace_.move_tab(false); break;
        case 57366: workspace_.move_tab(true); break;
        default:
            if (!key->text.empty()) insert(ttytk::utf8::encode(key->text));
            else if (key->codepoint >= 32 && (key->codepoint < 127 || key->codepoint > 159) &&
                     !(key->codepoint >= 57344 && key->codepoint < 63744))
                insert(ttytk::utf8::encode(key->codepoint));
        }
    }

    std::string tips;
    static constexpr std::size_t scroll_limit = 2048;

private:
    void insert(std::string_view text) {
        auto& tab = workspace_.active();
        if (text.size() > input_limit - tab.draft.size()) {
            tips = "Input exceeds 64 KiB.";
            return;
        }
        tab.draft.insert(tab.cursor, text);
        tab.cursor += text.size();
        normalize_cursor(tab);
    }

    static void erase_next(Tab& tab) {
        const auto end = ttytk::grapheme::next_break(tab.draft, tab.cursor);
        tab.draft.erase(tab.cursor, end - tab.cursor);
        normalize_cursor(tab);
    }

    void complete(Tab& tab) {
        const auto matches = workspace_.complete(tab);
        if (matches.words.empty()) {
            tips = "No completions";
            return;
        }
        std::vector<ttyutils::completion::Candidate> candidates;
        for (const auto& word : matches.words) candidates.push_back({word, {}, 0});
        const auto prefix = ttyutils::completion::Engine::common_prefix(candidates);
        if (prefix.size() > input_limit - tab.draft.size() + matches.end - matches.begin) return;
        tab.draft.replace(matches.begin, matches.end - matches.begin, prefix);
        tab.cursor = matches.begin + prefix.size();
        normalize_cursor(tab);
        if (matches.words.size() > 1) {
            for (const auto& word : matches.words) {
                if (!tips.empty()) tips += "    ";
                tips += word;
                if (tips.size() > 512) break;
            }
        }
    }

    Workspace& workspace_;
};

struct Box { std::size_t x, y, width, height; };

class Frame {
public:
    Frame(std::size_t rows, std::size_t columns) : cells(rows, columns) {
        fill({0, 0, columns, rows}, canvas);
    }

    void fill(Box box, Rgb color) {
        for (auto y = box.y; y < box.y + box.height; ++y)
            for (auto x = box.x; x < box.x + box.width; ++x)
                cells.at(y, x).background = color;
    }

    void glyph(std::size_t x, std::size_t y, std::string_view g, Rgb fg, Rgb bg,
               std::uint32_t attributes = 0) {
        cells.put(y, x, {std::string(g), attributes, fg, bg});
    }

    std::size_t text(Box box, std::string_view value, Rgb fg, Rgb bg, std::uint32_t attributes = 0) {
        std::size_t column = box.x;
        for (std::size_t i = 0; i < value.size() && column < box.x + box.width;) {
            const auto end = ttytk::grapheme::next_break(value, i);
            const auto symbol = value.substr(i, end - i);
            const auto width = static_cast<std::size_t>(std::max(1, ttytk::charwidth::of_grapheme(symbol)));
            if (column + width > box.x + box.width || symbol == "\n") break;
            glyph(column, box.y, symbol, fg, bg, attributes);
            column += width;
            i = end;
        }
        return column - box.x;
    }

    void line(Box box, std::string_view value, Rgb fg, Rgb bg, std::uint32_t attributes = 0) {
        box.height = 1;
        fill(box, bg);
        if (box.width > 2) {
            ++box.x;
            box.width -= 2;
        }
        text(box, value, fg, bg, attributes);
    }

    ttytk::CellBuffer cells;
};

Rgb tone_color(Tone tone) {
    switch (tone) {
    case Tone::input: return blue;
    case Tone::guest_output:
    case Tone::normal: return ink;
    case Tone::notice: return mint;
    case Tone::error: return red;
    }
    return ink;
}

std::vector<std::string_view> wrap(std::string_view text, std::size_t width) {
    std::vector<std::string_view> lines;
    std::size_t begin = 0, column = 0;
    for (std::size_t i = 0; i < text.size();) {
        const auto end = ttytk::grapheme::next_break(text, i);
        const auto symbol = text.substr(i, end - i);
        if (symbol == "\n") {
            lines.push_back(text.substr(begin, i - begin));
            begin = end;
            column = 0;
        } else {
            const auto cells = static_cast<std::size_t>(std::max(1, ttytk::charwidth::of_grapheme(symbol)));
            if (column != 0 && column + cells > width) {
                lines.push_back(text.substr(begin, i - begin));
                begin = i;
                column = 0;
            }
            column += cells;
        }
        i = end;
    }
    lines.push_back(text.substr(begin));
    return lines;
}

void output_pane(Frame& frame, Box box, Tab& tab) {
    frame.line(box, tab.scroll ? "OUTPUT  /  scrollback" : "OUTPUT  /  stack & messages",
               blue, well, bold);
    if (box.height < 2 || box.width < 5) return;
    const auto body = box.height - 1;
    const auto width = box.width - 2;
    if (tab.transcript.empty()) {
        frame.line({box.x, box.y + 1, box.width, 1}, "Try  3 4 add", dim, canvas);
        return;
    }

    struct Row { Tone tone; std::string text; };
    std::vector<Row> rows;
    const auto needed = body + tab.scroll;
    for (auto it = tab.transcript.rbegin(); it != tab.transcript.rend() && rows.size() < needed; ++it) {
        auto text = (it->tone == Tone::input ? "› " : "") + display_text(it->text);
        if (it->tone == Tone::guest_output && text.ends_with('\n')) text.pop_back();
        const auto lines = wrap(text, width);
        for (auto line = lines.rbegin(); line != lines.rend() && rows.size() < needed; ++line)
            rows.push_back({it->tone, std::string(*line)});
    }
    // Keep at least one visible history screen after resizing or clearing output.
    tab.scroll = std::min(tab.scroll, rows.size() > body ? rows.size() - body : 0);
    const auto end = std::min(rows.size(), tab.scroll + body);
    auto y = box.y + 1;
    for (auto i = end; i > tab.scroll; --i) {
        const auto& row = rows[i - 1];
        frame.text({box.x + 1, y++, width, 1}, row.text, tone_color(row.tone), canvas);
    }
}

Rgb pixel(const RasterPage& raster, std::size_t x, std::size_t y) {
    const auto at = (y * raster.width + x) * 4;
    const auto alpha = static_cast<unsigned>(raster.rgba[at + 3]);
    const auto composite = [&](std::size_t channel, unsigned base) {
        return static_cast<std::uint8_t>((raster.rgba[at + channel] * alpha + base * (255 - alpha) + 127) / 255);
    };
    return {composite(0, paper.red), composite(1, paper.green), composite(2, paper.blue)};
}

void preview_pane(Frame& frame, Box box, const ReplPreview& preview) {
    frame.fill(box, well);
    const auto title = preview.page_count() ? "PROOF  /  page " + std::to_string(preview.page_count())
                                            : "PROOF  /  preview";
    frame.line(box, title, copper, well, bold);
    if (box.height < 2) return;
    if (!preview.raster()) {
        const auto message = !preview.error().empty() ? "Raster unavailable" :
            preview.has_rasterizer() ? "Waiting for showpage" : "No rasterizer attached";
        frame.line({box.x, box.y + 1, box.width, 1}, message, dim, well);
        return;
    }
    if (box.width < 3) return;

    // Two vertical samples share a terminal cell. Fit the image in pixel space
    // before sampling so wide and tall pages retain their aspect ratio.
    const auto& raster = *preview.raster();
    const auto scale = std::min(static_cast<double>(box.width - 2) / raster.width,
                                static_cast<double>((box.height - 1) * 2) / raster.height);
    const auto columns = std::clamp(static_cast<std::size_t>(raster.width * scale), std::size_t{1}, box.width - 2);
    const auto pixels = std::clamp(static_cast<std::size_t>(raster.height * scale), std::size_t{1}, (box.height - 1) * 2);
    const auto rows = (pixels + 1) / 2;
    const auto x0 = box.x + (box.width - columns) / 2;
    const auto y0 = box.y + 1 + (box.height - 1 - rows) / 2;
    const auto sample = [](std::size_t i, std::size_t extent, std::size_t count) {
        return std::min(extent - 1, static_cast<std::size_t>(
            (static_cast<long double>(i) + 0.5L) * extent / count));
    };
    for (std::size_t row = 0; row < rows; ++row) {
        const auto top = sample(row * 2, raster.height, pixels);
        const auto bottom = sample(row * 2 + 1, raster.height, pixels);
        for (std::size_t col = 0; col < columns; ++col) {
            const auto x = sample(col, raster.width, columns);
            const auto lower = row * 2 + 1 < pixels ? pixel(raster, x, bottom) : well;
            frame.glyph(x0 + col, y0 + row, "▀", pixel(raster, x, top), lower);
        }
    }
}

Rgb syntax_color(Syntax kind, std::string_view word, const Workspace& workspace) {
    switch (kind) {
    case Syntax::comment: return dim;
    case Syntax::string: return mint;
    case Syntax::literal: return blue;
    case Syntax::number: return copper;
    case Syntax::bracket: return copper;
    case Syntax::directive: return blue;
    case Syntax::word: return workspace.operators.contains(word) ? blue : ink;
    default: return ink;
    }
}

void input_pane(Frame& frame, Box box, Workspace& workspace) {
    const auto& tab = workspace.active();
    const auto parsed = analyze(tab.draft);
    frame.line(box, parsed.incomplete ? "INPUT  /  continued" : "INPUT  /  PostScript", copper, well, bold);
    if (box.width < 5 || box.height <= 1) return;
    std::optional<BracketPair> match;
    for (const auto& pair : parsed.pairs) {
        const auto at_bracket = [&](std::size_t at) {
            return at <= tab.cursor && tab.cursor < at + pair.width;
        };
        if (at_bracket(pair.open) || at_bracket(pair.close)) {
            match = pair;
            break;
        }
        if (!match && (tab.cursor == pair.open + pair.width || tab.cursor == pair.close + pair.width))
            match = pair;
    }

    // Store display positions so the editor can be scrolled to its cursor
    // even when a paste spans more lines than fit in the pane.
    const auto width = box.width - 3;
    struct Glyph { std::size_t offset, size, row, column; };
    std::vector<Glyph> glyphs;
    std::size_t row = 0, column = 0, caret = 0;
    for (std::size_t i = 0; i <= tab.draft.size();) {
        const auto end = ttytk::grapheme::next_break(tab.draft, i);
        const auto grapheme = std::string_view(tab.draft).substr(i, end - i);
        const auto newline = grapheme == "\n";
        const auto cells = grapheme == "\t" ? std::min<std::size_t>(4, width) :
            static_cast<std::size_t>(std::max(1, ttytk::charwidth::of_grapheme(grapheme)));
        if (!newline && (column == width || column + cells > width)) {
            ++row;
            column = 0;
        }
        if (i == tab.cursor) caret = row;
        glyphs.push_back({i, end - i, row, column});
        if (i == tab.draft.size()) break;
        if (newline) { ++row; column = 0; }
        else column += cells;
        i = end;
    }
    const auto body = box.height - 1;
    const auto first = std::min(caret > body / 2 ? caret - body / 2 : 0,
                                row + 1 > body ? row + 1 - body : 0);
    for (std::size_t y = 0; y < body && first + y <= row; ++y)
        frame.glyph(box.x, box.y + 1 + y, first + y ? "·" : "›", copper, canvas, bold);

    auto span = parsed.spans.begin();
    for (const auto& glyph : glyphs) {
        if (glyph.row < first) continue;
        if (glyph.row - first >= body) break;
        while (span != parsed.spans.end() && span->end <= glyph.offset) ++span;
        auto color = ink;
        if (span != parsed.spans.end() && glyph.offset >= span->begin) {
            const auto word = std::string_view(tab.draft).substr(span->begin, span->end - span->begin);
            color = syntax_color(span->kind, word, workspace);
        }
        auto background = canvas;
        if (match && ((glyph.offset >= match->open && glyph.offset < match->open + match->width) ||
                      (glyph.offset >= match->close && glyph.offset < match->close + match->width))) {
            color = canvas;
            background = mint;
        }
        if (glyph.offset == tab.cursor) {
            color = canvas;
            background = copper;
        }
        const auto value = std::string_view(tab.draft).substr(glyph.offset, glyph.size);
        const auto position = Box{box.x + 2 + glyph.column, box.y + 1 + glyph.row - first,
                                  std::max<std::size_t>(1, width - glyph.column), 1};
        const auto display = value.empty() || value == "\n" ? " " : display_text(value);
        frame.text(position, display, color, background);
    }
}

Frame paint(std::size_t rows, std::size_t columns, Workspace& workspace, const Editor& editor) {
    Frame frame(rows, columns);
    frame.line({0, 0, columns, 1}, "QUOIN  /  POSTSCRIPT WORKBENCH", copper, well, bold);
    if (rows < 8 || columns < 24) {
        if (rows > 1) frame.line({0, 1, columns, 1}, "Resize terminal  /  Ctrl-Q exits", ink, canvas);
        return frame;
    }

    frame.fill({0, 1, columns, 1}, well);
    std::size_t x = 1;
    // Keep the selected tab visible when multiple long names overflow the strip.
    auto first = workspace.selected;
    auto remaining = columns - 2;
    while (first > 0 && workspace.tabs[first]->title.size() + 6 < remaining) {
        remaining -= workspace.tabs[first]->title.size() + 6;
        --first;
    }
    if (first > 0) x += frame.text({x, 1, columns - x, 1}, "‹ ", dim, well);
    for (auto i = first; i < workspace.tabs.size() && x + 1 < columns; ++i) {
        const bool active = i == workspace.selected;
        const auto& name = workspace.tabs[i]->title;
        x += frame.text({x, 1, columns - x - 1, 1}, " " + name + " ", active ? canvas : ink,
                        active ? copper : well, active ? bold : 0);
        ++x;
    }

    const auto input_rows = std::clamp(rows / 4, std::size_t{2}, std::size_t{8});
    const auto input_y = rows - input_rows - 1;
    Box output{0, 2, columns, input_y - 2};
    auto& tab = workspace.active();
    if (tab.preview_visible) {
        if (columns >= 72) {
            const auto split = columns * 3 / 5;
            output.width = split;
            frame.fill({split, 2, 1, output.height}, rule);
            preview_pane(frame, {split + 1, 2, columns - split - 1, output.height}, tab.preview);
        } else if (output.height >= 4) {
            const auto preview_rows = output.height / 2;
            output.height -= preview_rows;
            preview_pane(frame, {0, 2 + output.height, columns, preview_rows}, tab.preview);
        }
    }
    output_pane(frame, output, tab);
    input_pane(frame, {0, input_y, columns, input_rows}, workspace);
    frame.line({0, rows - 1, columns, 1}, editor.tips.empty() ?
               "Tab Complete   F2/F3 Tabs   PgUp/PgDn Output   {!help}   Ctrl-Q Quit" :
               display_text(editor.tips), dim, well);
    return frame;
}

} // namespace
} // namespace repl

int run_repl(const ReplOptions& options) {
    using namespace repl;
    const auto* term = std::getenv("TERM");
    if (!::isatty(STDIN_FILENO) || !::isatty(STDOUT_FILENO) || (term && std::string_view(term) == "dumb"))
        return run_repl_batch(std::cin, std::cout, options);

    Workspace workspace(options);
    Editor editor(workspace);
    Input input;
    Terminal terminal;
    if (!terminal.active()) return run_repl_batch(std::cin, std::cout, options);
    ttytk::Renderer renderer;
    ttytk::TermMode modes;
    modes.set(ttytk::Mode::AltScreen);
    modes.set(ttytk::Mode::BracketedPaste);
    modes.reset(ttytk::Mode::AutoWrap);
    modes.reset(ttytk::Mode::CursorVisible);
    renderer.set_terminal_state(modes);

    std::size_t previous_rows = 0, previous_columns = 0;
    bool dirty = true;
    while (!workspace.quit && !exit_signal) {
        const auto size = ttytk::winsize::get(STDOUT_FILENO);
        const auto rows = size && size.value().rows ? std::min(size.value().rows, 256U) : 24U;
        const auto columns = size && size.value().columns ? std::min(size.value().columns, 512U) : 80U;
        if (dirty || rows != previous_rows || columns != previous_columns) {
            renderer.render(paint(rows, columns, workspace, editor).cells, std::cout);
            renderer.flush(std::cout);
            if (!std::cout) return 2;
            previous_rows = rows;
            previous_columns = columns;
            dirty = false;
        }

        struct pollfd descriptor {STDIN_FILENO, POLLIN, 0};
        const auto ready = ::poll(&descriptor, 1, 100);
        if (ready < 0 && errno != EINTR) return 2;
        if (ready <= 0) continue;
        char buffer[4096];
        const auto count = ::read(STDIN_FILENO, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        input.feed({buffer, static_cast<std::size_t>(count)}, [&](const Event& event) {
            editor.handle(event);
        });
        dirty = true;
    }
    return exit_signal ? 128 + exit_signal : 0;
}

} // namespace quoinstone::postscript
