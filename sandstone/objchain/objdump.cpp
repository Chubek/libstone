// Standalone AMD64 ELF disassembly viewer. Instruction decoding is delegated
// to GNU objdump; no shell is involved in launching it.
#include <TTyUtils/TTyUtils-App.hpp>
#include <TTyUtils/TTyUtils-Pager.hpp>

#include <elf.h>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <poll.h>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr std::size_t output_limit = 64u * 1024u * 1024u;

std::string safe_text(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (unsigned char c : text)
        result += (c == '\n' || c == '\t' || (c >= 32 && c < 127)) ? char(c) : '?';
    return result;
}

bool valid_input(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    Elf64_Ehdr h{};
    return bool(in.read(reinterpret_cast<char*>(&h), sizeof h)) &&
        std::memcmp(h.e_ident, ELFMAG, SELFMAG) == 0 &&
        h.e_ident[EI_CLASS] == ELFCLASS64 && h.e_ident[EI_DATA] == ELFDATA2LSB &&
        h.e_ident[EI_VERSION] == EV_CURRENT && h.e_version == EV_CURRENT &&
        h.e_type == ET_REL && h.e_machine == EM_X86_64;
}

bool disassemble(const std::string& file, const std::string& section, bool all,
                 bool intel, bool demangle, bool no_bytes, std::string& output) {
    int fds[2], errors[2];
    if (pipe(fds) != 0) { std::cerr << "objchain-objdump: pipe: " << std::strerror(errno) << '\n'; return false; }
    if (pipe(errors) != 0) {
        std::cerr << "objchain-objdump: pipe: " << std::strerror(errno) << '\n';
        close(fds[0]); close(fds[1]); return false;
    }
    const pid_t pid = fork();
    if (pid == 0) {
        close(fds[0]);
        close(errors[0]);
        if (dup2(fds[1], STDOUT_FILENO) < 0 || dup2(errors[1], STDERR_FILENO) < 0) _exit(127);
        close(fds[1]);
        close(errors[1]);
        std::vector<std::string> args{"objdump", all ? "-D" : "-d", "-r", "-w"};
        if (intel) { args.emplace_back("-M"); args.emplace_back("intel"); }
        if (demangle) args.emplace_back("--demangle");
        if (no_bytes) args.emplace_back("--no-show-raw-insn");
        if (!section.empty()) { args.emplace_back("-j"); args.push_back(section); }
        args.emplace_back("--");
        args.push_back(file);
        std::vector<char*> argv;
        for (auto& arg : args) argv.push_back(arg.data());
        argv.push_back(nullptr);
        execvp(argv[0], argv.data());
        std::fprintf(stderr, "objchain-objdump: cannot execute objdump: %s\n", std::strerror(errno));
        _exit(127);
    }
    close(fds[1]);
    close(errors[1]);
    if (pid < 0) {
        std::cerr << "objchain-objdump: fork: " << std::strerror(errno) << '\n';
        close(fds[0]); close(errors[0]); return false;
    }
    bool ok = true;
    std::string diagnostics;
    pollfd streams[2]{{fds[0], POLLIN, 0}, {errors[0], POLLIN, 0}};
    std::size_t total = 0;
    char buf[8192];
    while (streams[0].fd >= 0 || streams[1].fd >= 0) {
        int ready;
        do { ready = poll(streams, 2, -1); } while (ready < 0 && errno == EINTR);
        if (ready < 0) { std::cerr << "objchain-objdump: poll: " << std::strerror(errno) << '\n'; ok = false; break; }
        for (int i = 0; i < 2; ++i) {
            if (streams[i].fd < 0 || !streams[i].revents) continue;
            const auto n = read(streams[i].fd, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) { std::cerr << "objchain-objdump: read: " << std::strerror(errno) << '\n'; ok = false; break; }
            if (n == 0) { close(streams[i].fd); streams[i].fd = -1; continue; }
            if (static_cast<std::size_t>(n) > output_limit - total) {
                std::cerr << "objchain-objdump: output exceeds 64 MiB\n"; ok = false; break;
            }
            total += static_cast<std::size_t>(n);
            (i == 0 ? output : diagnostics) += safe_text(std::string(buf, static_cast<std::size_t>(n)));
        }
        if (!ok) break;
    }
    for (auto& stream : streams) if (stream.fd >= 0) close(stream.fd);
    if (!diagnostics.empty()) std::cerr << diagnostics;
    int status = 0;
    pid_t waited;
    do { waited = waitpid(pid, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited < 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::cerr << "objchain-objdump: objdump failed\n"; ok = false;
    }
    return ok;
}

class Viewer final : public ttyutils::ui::Widget {
public:
    Viewer(ttyutils::app::App& app, std::string text, bool light)
        : app_(app), pager_(ttyutils::pager::Source{std::move(text)}) {
        ttyutils::theme::Theme theme;
        theme.set_role("body", {.foreground = light ? ttytk::color::Rgb{20, 20, 20} : ttytk::color::Rgb{220, 220, 220},
                                .background = light ? ttytk::color::Rgb{245, 245, 245} : ttytk::color::Rgb{20, 24, 32}});
        theme.set_role("status", {.foreground = light ? ttytk::color::Rgb{255, 255, 255} : ttytk::color::Rgb{0, 0, 0},
                                  .background = light ? ttytk::color::Rgb{40, 60, 90} : ttytk::color::Rgb{120, 190, 220}});
        body_ = theme.role("body"); status_ = theme.role("status");
        pager_.set_style(body_);
        set_style(body_);
    }
    void paint(ttyutils::ui::Canvas& canvas) override {
        auto r = rect();
        pager_.set_rect({r.x, r.y, r.width, std::max(0, r.height - 1)});
        pager_.render(canvas);
        if (r.height > 0) {
            std::string status = searching_ ? "/" + query_ :
                (message_.empty() ? "q quit | j/k scroll | Space/b page | / search | n/N next/prev" : message_);
            canvas.text(r.x, r.y + r.height - 1, status.substr(0, static_cast<std::size_t>(std::max(0, r.width))), status_);
        }
    }
    bool handle(const ttytk::input::Event& event) override {
        const auto* key = std::get_if<ttytk::input::Key>(&event);
        if (!key || key->event_type == 3) return false;
        auto c = key->codepoint;
        if (searching_) {
            if (c == 27) searching_ = false;
            else if (c == '\r' || c == '\n') { searching_ = false; find(true); }
            else if (c == 127 || c == 8) { if (!query_.empty()) query_.pop_back(); }
            else if (c >= 32 && c < 127) query_ += static_cast<char>(c);
        } else if (c == 'q') app_.quit();
        else if (c == '/') { query_.clear(); searching_ = true; message_.clear(); }
        else if (c == 'n' || c == 'N') find(c == 'n');
        else if (c == 'j' || c == 57353) pager_.scroll_to(pager_.offset() + 1);
        else if (c == 'k' || c == 57352) pager_.scroll_to(pager_.offset() ? pager_.offset() - 1 : 0);
        else if (c == ' ' || c == 57355) pager_.scroll_to(pager_.offset() + pager_.visible_length());
        else if (c == 'b' || c == 57354) pager_.scroll_to(pager_.offset() > pager_.visible_length() ? pager_.offset() - pager_.visible_length() : 0);
        else if (c == 'g') pager_.scroll_to(0);
        else if (c == 'G') pager_.scroll_to(pager_.length());
        else return false;
        invalidate(rect()); return true;
    }
private:
    void find(bool forward) {
        if (query_.empty()) return;
        message_ = pager_.find(ttyutils::search::Query::literal(query_), forward) ? "" : "No match";
    }
    ttyutils::app::App& app_;
    ttyutils::pager::Pager pager_;
    ttyutils::theme::Style body_, status_;
    std::string query_, message_;
    bool searching_{};
};
}

int main(int argc, char** argv) {
    std::string file, section;
    bool all = false, intel = false, plain = false, light = false;
    bool demangle = false, no_bytes = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--help") {
            std::cout << "usage: objchain-objdump [--plain] [--all] [--intel] [--demangle] [--no-bytes] [--light] [--section NAME] [--] INPUT.o\n";
            return 0;
        } else if (a == "--plain") plain = true;
        else if (a == "--all") all = true;
        else if (a == "--intel") intel = true;
        else if (a == "--demangle") demangle = true;
        else if (a == "--no-bytes") no_bytes = true;
        else if (a == "--light") light = true;
        else if (a == "--section" && i + 1 < argc) section = argv[++i];
        else if (a == "--" && file.empty() && i + 1 == argc - 1) file = argv[++i];
        else if (!a.empty() && a[0] != '-' && file.empty()) file = a;
        else { std::cerr << "objchain-objdump: invalid arguments (try --help)\n"; return 2; }
    }
    if (file.empty()) { std::cerr << "objchain-objdump: missing input (try --help)\n"; return 2; }
    if (!valid_input(file)) { std::cerr << "objchain-objdump: not an AMD64 ELF64 relocatable object: " << safe_text(file) << '\n'; return 1; }
    std::string text;
    if (!disassemble(file, section, all, intel, demangle, no_bytes, text)) return 1;
    if (plain || !isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        std::cout << text;
        return std::cout ? 0 : 1;
    }
    ttyutils::app::App app;
    app.set_root(std::make_unique<Viewer>(app, std::move(text), light));
    return app.run();
}
