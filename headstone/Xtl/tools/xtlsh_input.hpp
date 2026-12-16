#pragma once

#include <TTyUtils/TTyUtils-App.hpp>
#include <stdexcept>

namespace xtlsh {

// Use TTyPack's input decoder on whole reports. App's default VT input pump
// delivers CSI reports and ordinary text separately, so it cannot group a
// bracketed paste into one non-submitting editor operation.
class TerminalInput {
public:
    TerminalInput(ttyutils::app::App& app, std::size_t limit) : app_(app), limit_(limit) {
        if (tcgetattr(STDIN_FILENO, &before_) < 0)
            throw std::runtime_error("cannot read terminal settings");
        auto raw = before_;
        cfmakeraw(&raw);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        watch_ = app_.loop().watch(STDIN_FILENO, ttyutils::loop::Readable,
                                 [this](const ttyutils::loop::Event&) { read_keys(); });
        if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0) {
            watch_.cancel();
            throw std::runtime_error("cannot set raw terminal mode");
        }
        terminal_write("\x1b[?25l\x1b[?2004h");
    }

    ~TerminalInput() {
        watch_.cancel();
        escape_.cancel();
        terminal_write("\x1b[?2004l\x1b[?25h");
        while (tcsetattr(STDIN_FILENO, TCSANOW, &before_) < 0 && errno == EINTR) {}
    }
    TerminalInput(const TerminalInput&) = delete;
    TerminalInput& operator=(const TerminalInput&) = delete;

private:
    using Text = std::string_view;
    static constexpr Text paste_open{"\x1b[200~"}, paste_close{"\x1b[201~"};

    static void terminal_write(Text bytes) noexcept {
        while (!bytes.empty()) {
            const auto sent = write(STDOUT_FILENO, bytes.data(), bytes.size());
            if (sent > 0) bytes.remove_prefix(static_cast<std::size_t>(sent));
            else if (sent == 0 || errno != EINTR) return;
        }
    }

    void read_keys() {
        std::array<char, 4096> incoming;
        const auto count = read(STDIN_FILENO, incoming.data(), incoming.size());
        if (count > 0) {
            escape_.cancel();
            queued_.append(incoming.data(), static_cast<std::size_t>(count));
            process();
            if (!pasting_ && queued_ == "\x1b") {
                escape_ = app_.loop().after(std::chrono::milliseconds(40), [this] {
                    if (queued_ == "\x1b") queued_.clear();
                });
            }
        } else if (count == 0 || (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK)) {
            watch_.cancel();
            app_.quit();
        }
    }

    void process() {
        Text remaining(queued_);
        while (!remaining.empty()) {
            if (pasting_) {
                if (!paste(remaining)) break;
                continue;
            }
            const auto consumed = one_key(remaining);
            if (!consumed) break;
            remaining.remove_prefix(consumed);
        }
        queued_.erase(0, queued_.size() - remaining.size());
    }

    bool paste(Text& remaining) {
        const auto end = remaining.find(paste_close);
        if (end == Text::npos && remaining.size() < paste_close.size()) return false;
        const auto available = end == Text::npos ? remaining.size() - paste_close.size() + 1 : end;
        if (available > limit_ - pasted_.size()) {
            oversized_ = true;
            pasted_.clear();
        }
        if (!oversized_) pasted_ += remaining.substr(0, available);
        remaining.remove_prefix(available);
        if (end == Text::npos) return false;
        remaining.remove_prefix(paste_close.size());
        if (!oversized_) {
            // Treat CRLF and CR from terminal clipboards as editor newlines.
            std::string normalized;
            normalized.reserve(pasted_.size());
            for (std::size_t i = 0; i < pasted_.size(); ++i) {
                if (pasted_[i] == '\r') {
                    if (i + 1 < pasted_.size() && pasted_[i + 1] == '\n') ++i;
                    normalized += '\n';
                } else normalized += pasted_[i];
            }
            app_.dispatch(ttytk::input::Paste{std::move(normalized)});
        }
        pasted_.clear();
        oversized_ = false;
        pasting_ = false;
        return true;
    }

    std::size_t one_key(Text bytes) {
        using namespace ttytk::input;
        const auto first = static_cast<unsigned char>(bytes.front());
        if (first == 0x1b) {
            if (bytes.size() == 1) return 0;
            if (bytes[1] == '[' || bytes[1] == 'O') {
                // CSI/SS3 reports end on an ASCII final byte. Escape starts
                // a fresh report if the current one is malformed.
                for (std::size_t i = 2; i < bytes.size(); ++i) {
                    const auto byte = static_cast<unsigned char>(bytes[i]);
                    if (byte < 0x20 || byte > 0x7e) return i;
                    if (byte < 0x40) continue;
                    const auto sequence = bytes.substr(0, i + 1);
                    if (sequence == paste_open) pasting_ = true;
                    else if (const auto event = decode_seq(sequence)) app_.dispatch(event.value());
                    return i + 1;
                }
                return bytes.size() > 128 ? bytes.size() : 0;
            }
            if (bytes[1] == '\x1b') return 1;
            const auto ch = ttytk::detail::decode_utf8_scalar(bytes, 1);
            if (!ch.valid && incomplete_utf8(bytes.substr(1))) return 0;
            app_.dispatch(Key{ch.value == U'\n' ? U'\r' : ch.value, 2});
            return ch.length + 1;
        }
        if (first < 0x20 || first == 0x7f) {
            if (first == '\n' || first == '\r') app_.dispatch(Key{U'\r'});
            else if (first == 8 || first == 9 || first == 127) app_.dispatch(Key{first});
            else if (first >= 1 && first <= 26) app_.dispatch(Key{static_cast<char32_t>(U'a' + first - 1), 4});
            return 1;
        }
        const auto ch = ttytk::detail::decode_utf8_scalar(bytes, 0);
        if (!ch.valid && incomplete_utf8(bytes)) return 0;
        app_.dispatch(Key{ch.value});
        return ch.length;
    }

    static bool incomplete_utf8(Text bytes) {
        const auto lead = static_cast<unsigned char>(bytes.front());
        const std::size_t length = lead < 0xc2 || lead > 0xf4 ? 1 :
                                   lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        return bytes.size() < length && std::all_of(bytes.begin() + 1, bytes.end(), [](unsigned char ch) {
            return (ch & 0xc0) == 0x80;
        });
    }

    ttyutils::app::App& app_;
    std::size_t limit_;
    struct termios before_ {};
    ttyutils::loop::FdWatch watch_;
    ttyutils::loop::Timer escape_;
    std::string queued_;
    std::string pasted_;
    bool pasting_{};
    bool oversized_{};
};

} // namespace xtlsh
