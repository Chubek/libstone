#pragma once

#include <TTyTk/TTyTk-VirtTools.hpp>
#include <TTyTk/TTyTk-PsuedoTerm.hpp>
#include <TTyTk/TTyTk-Winsize.hpp>
#include <TTyUtils/TTyUtils-EventLoop.hpp>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstddef>
#include <fcntl.h>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>
#include <vector>

namespace ttyutils::term {

/// Bounded history of primary screen rows that have scrolled off the top.
class Scrollback {
public:
    explicit Scrollback(const std::size_t limit = 10000) : limit_(limit) {}

    void push(std::string line) {
        if (limit_ == 0) return;
        if (lines_.size() == limit_) lines_.erase(lines_.begin());
        lines_.push_back(std::move(line));
    }
    [[nodiscard]] auto lines() const noexcept -> const std::vector<std::string>& { return lines_; }
    void clear() { lines_.clear(); }

private:
    std::size_t limit_;
    std::vector<std::string> lines_;
};

/// Streaming VT/xterm emulation uses the same engine as the headless
/// terminal, so screen editing, modes and device reports stay consistent.
class Emulator {
public:
    Emulator(std::size_t rows = 24, std::size_t columns = 80) : engine_(rows, columns) {
        engine_.transcript_limit(0);
    }
    void reset() { bind(); engine_.reset(); }
    void resize(std::size_t rows, std::size_t columns) {
        engine_.screen().resize(rows, columns);
        bind(); engine_.input({});
    }
    void feed(std::string_view bytes) { bind(); engine_.input(bytes); }
    [[nodiscard]] auto screen() const -> const std::vector<std::string>& {
        text_.resize(cells().rows());
        for (std::size_t row = 0; row < cells().rows(); ++row) {
            auto& line = text_[row]; line.clear();
            for (std::size_t col = 0; col < cells().columns(); ++col) {
                const auto& cell = cells().at(row, col);
                if (!cell.continuation) line += cell.grapheme;
            }
        }
        return text_;
    }
    [[nodiscard]] auto cells() const noexcept -> const ttytk::CellBuffer& { return engine_.screen(); }
    [[nodiscard]] auto scrollback() noexcept -> Scrollback& { return scrollback_; }
    [[nodiscard]] auto cursor_row() const noexcept -> std::size_t { return engine_.cursor_row(); }
    [[nodiscard]] auto cursor_column() const noexcept -> std::size_t { return engine_.cursor_column(); }
    [[nodiscard]] auto modes() const noexcept -> const ttytk::TermMode& { return engine_.modes(); }
    [[nodiscard]] auto cursor_style() const noexcept -> unsigned { return engine_.cursor_style(); }
    [[nodiscard]] auto mouse_reporting() const noexcept -> bool {
        using ttytk::Mode;
        return modes().test(Mode::MouseX10) || modes().test(Mode::Mouse) ||
               modes().test(Mode::MouseButtonEvent) || modes().test(Mode::MouseAnyEvent);
    }
    [[nodiscard]] auto paste(std::string_view text) const -> std::string {
        if (!modes().test(ttytk::Mode::BracketedPaste)) return std::string(text);
        // Remove ESC from bracketed data to prevent a forged closing delimiter.
        std::string result = "\x1b[200~";
        for (auto ch : text) if (ch != '\x1b') result += ch;
        return result + "\x1b[201~";
    }
    [[nodiscard]] auto focus(bool focused) const -> std::string {
        return modes().test(ttytk::Mode::FocusReport) ? (focused ? "\x1b[I" : "\x1b[O") : "";
    }
    [[nodiscard]] auto arrow(char direction) const -> std::string {
        if (direction < 'A' || direction > 'D') return {};
        return std::string(modes().test(ttytk::Mode::CursorKeys) ? "\x1bO" : "\x1b[") + direction;
    }
    void on_osc(std::function<void(std::string, std::string)> callback) { osc_callback_ = std::move(callback); }
    void on_title(std::function<void(std::string)> callback) { title_callback_ = std::move(callback); }
    void on_cwd(std::function<void(std::string)> callback) { cwd_callback_ = std::move(callback); }
    void on_response(std::function<void(std::string_view)> callback) { response_ = std::move(callback); }
    void on_dcs(std::function<void(std::string_view)> callback) { dcs_ = std::move(callback); }
    void on_bell(std::function<void()> callback) { bell_ = std::move(callback); }

private:
    void bind() {
        // Rebind after copies or moves; callback views are valid during dispatch.
        engine_.on_scrollback([this](std::string line) { scrollback_.push(std::move(line)); });
        engine_.on_clear_history([this] { scrollback_.clear(); });
        engine_.on_response([this](std::string_view bytes) { if (response_) response_(bytes); });
        engine_.on_dcs([this](std::string_view bytes) { if (dcs_) dcs_(bytes); });
        engine_.on_bell([this] { if (bell_) bell_(); });
        engine_.on_osc([this](std::string_view sequence) {
            const auto separator = sequence.find(';');
            if (separator == std::string_view::npos) return;
            std::string command(sequence.substr(0, separator)), payload(sequence.substr(separator + 1));
            if (auto callback = title_callback_; callback && (command == "0" || command == "2")) callback(payload);
            if (auto callback = cwd_callback_; callback && command == "7") callback(payload);
            // Clipboard, hyperlinks and graphics are host-policy events only.
            if (auto callback = osc_callback_) callback(command, payload);
        });
    }
    ttytk::VirtualTerm engine_;
    Scrollback scrollback_;
    mutable std::vector<std::string> text_;
    std::function<void(std::string, std::string)> osc_callback_;
    std::function<void(std::string)> title_callback_, cwd_callback_;
    std::function<void(std::string_view)> response_, dcs_;
    std::function<void()> bell_;
};

/// Owns a child PTY and connects it to a streaming emulator.
class Terminal {
public:
    Terminal() {
        emulator_.on_response([this](std::string_view response) { (void)write(response); });
    }
    Terminal(const Terminal&) = delete;
    auto operator=(const Terminal&) -> Terminal& = delete;
    ~Terminal() { close(); }

    [[nodiscard]] auto spawn(const std::vector<std::string>& command) -> bool {
        if (command.empty() || command.front().empty()) return false;
        std::vector<std::string> arguments(command.begin() + 1, command.end());
        auto process = ttytk::PTY::fork(command.front(), arguments, size_);
        if (!process) return false;
        const int fd = process.value().master_fd();
        const int flags = ::fcntl(fd, F_GETFL);
        if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
            stop_child(process.value());
            return false;
        }
        close();
        emulator_.reset();
        pty_ = std::move(process).value();
        return true;
    }

    void attach(loop::Loop& loop) {
        watch_.cancel();
        if (pty_) watch_ = loop.watch(pty_->master_fd(), pending_.empty() ? loop::Readable : loop::Readable | loop::Writable,
            [this](const loop::Event& event) {
                if (event.kind == loop::Event::Kind::writable) (void)flush();
                else pump();
            });
    }
    [[nodiscard]] auto resize(const ttytk::winsize::Size size) -> bool {
        if (size.rows > std::numeric_limits<unsigned short>::max() ||
            size.columns > std::numeric_limits<unsigned short>::max() ||
            size.pixel_width > std::numeric_limits<unsigned short>::max() ||
            size.pixel_height > std::numeric_limits<unsigned short>::max()) return false;
        if (pty_ && !pty_->resize(size)) return false;
        size_ = size;
        emulator_.resize(size.rows, size.columns);
        return true;
    }
    void on_title(std::function<void(std::string)> callback) { emulator_.on_title(std::move(callback)); }
    void on_cwd(std::function<void(std::string)> callback) { emulator_.on_cwd(std::move(callback)); }
    void on_osc(std::function<void(std::string, std::string)> callback) { emulator_.on_osc(std::move(callback)); }
    [[nodiscard]] auto emulator() noexcept -> Emulator& { return emulator_; }
    void on_output(std::function<void(std::string_view)> callback) { output_ = std::move(callback); }
    [[nodiscard]] auto write(const std::string_view text) -> bool {
        if (!pty_ || text.size() > 1024 * 1024 - pending_.size()) return false;
        pending_.append(text);
        return flush();
    }
    [[nodiscard]] auto flush() -> bool {
        if (!pty_) return false;
        while (!pending_.empty()) {
            const auto written = pty_->write(pending_);
            if (written && written.value()) pending_.erase(0, written.value());
            else if (!written && written.error().code != EAGAIN && written.error().code != EWOULDBLOCK) {
                pending_.clear(); return false;
            } else {
                watch_.set_events(loop::Readable | loop::Writable);
                return true; // accepted into the pending queue
            }
        }
        watch_.set_events(loop::Readable);
        return true;
    }
    [[nodiscard]] auto pending_bytes() const noexcept -> std::size_t { return pending_.size(); }
    /// Forward an already encoded terminal mouse report only while requested by the child.
    [[nodiscard]] auto write_mouse(const std::string_view report) -> bool {
        return emulator_.mouse_reporting() && write(report);
    }
    void pump() {
        if (!pty_) return;
        char buffer[4096];
        const auto result = pty_->read(buffer, sizeof(buffer));
        if (result && result.value() != 0) {
            const std::string_view bytes(buffer, result.value());
            emulator_.feed(bytes);
            if (auto callback = output_) callback(bytes);
        }
        else if (result || (result.error().code != EAGAIN && result.error().code != EWOULDBLOCK &&
                            result.error().code != EINTR)) {
            watch_.cancel();
            (void)pty_->wait(true);
        }
    }
    /// Close the PTY and terminate/reap any child still owned by this terminal.
    void close() noexcept {
        watch_.cancel();
        if (pty_) stop_child(*pty_);
        pty_.reset();
        pending_.clear();
    }

private:
    static void stop_child(ttytk::PTY& pty) noexcept {
        if (pty.child_pid() <= 0) return;
        const auto waited = pty.wait(true);
        if (waited && !waited.value()) {
            const auto pid = pty.child_pid();
            (void)::kill(-pid, SIGKILL);
            (void)::kill(pid, SIGKILL);
            (void)pty.wait();
        }
    }
    std::optional<ttytk::PTY> pty_;
    ttytk::winsize::Size size_{24, 80};
    Emulator emulator_;
    loop::FdWatch watch_;
    std::string pending_;
    std::function<void(std::string_view)> output_;
};

inline void hook_osc(Emulator& emulator, std::function<void(std::string, std::string)> callback) {
    emulator.on_osc(std::move(callback));
}

}  // namespace ttyutils::term
