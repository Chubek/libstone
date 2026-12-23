#include "Polyflow.hpp"

#include <charconv>
#include <iostream>
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>

namespace {

namespace detail = polyflow::monitor_detail;
using polyflow::task_state;

volatile sig_atomic_t running = 1;

void stop(int) {
    running = 0;
}

class Terminal {
    termios saved_{};
    bool active_ = false;

public:
    Terminal() {
        if (!::isatty(STDOUT_FILENO) || ::tcgetattr(STDIN_FILENO, &saved_) != 0) return;
        auto raw = saved_;
        raw.c_lflag &= ~(ICANON | ECHO);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        active_ = ::tcsetattr(STDIN_FILENO, TCSANOW, &raw) == 0;
        if (active_) std::cout << "\033[?25l";
    }

    ~Terminal() {
        if (!active_) return;
        ::tcsetattr(STDIN_FILENO, TCSANOW, &saved_);
        std::cout << "\033[?25h" << std::flush;
    }

    bool active() const { return active_; }
};

void render(std::string_view id, detail::snapshot& data, bool interactive) {
    std::ranges::sort(data.tasks, {}, &detail::task_status::id);
    std::array<std::size_t, 6> counts{};
    for (const auto& task : data.tasks) {
        if (task.state < counts.size()) ++counts[task.state];
    }

    std::size_t rows = data.tasks.size();
    if (interactive) {
        std::cout << "\033[2J\033[H";
        winsize size{};
        if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_row > 0)
            rows = std::min(rows, static_cast<std::size_t>(std::max(0, size.ws_row - 6)));
    }

    std::cout << "Polyflow Monitor | " << id << " | PID " << data.pid
              << (data.finished ? " | Finished\n" : " | Active\n");
    for (unsigned state = 0; state < counts.size(); ++state)
        std::cout << polyflow::to_string(static_cast<task_state>(state)) << '=' << counts[state] << ' ';
    std::cout << "\n\n" << std::left << std::setw(22) << "ID" << std::setw(12) << "STATE" << "NAME\n";
    for (std::size_t i = 0; i < rows; ++i) {
        const auto& task = data.tasks[i];
        std::cout << std::setw(22) << task.id << std::setw(12)
                  << (task.state < counts.size() ? polyflow::to_string(static_cast<task_state>(task.state)) : "Unknown")
                  << task.name << '\n';
    }
    if (interactive) {
        if (rows < data.tasks.size()) std::cout << "... " << data.tasks.size() - rows << " more\n";
        std::cout << "[q] quit\n";
    }
    std::cout << std::flush;
}

int show_taskflow(std::string_view id) {
    auto snapshot = detail::read_snapshot(id);
    if (!snapshot) {
        std::cerr << "No monitored taskflow found for ID: " << id << '\n';
        return 1;
    }

    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    Terminal terminal;
    do {
        render(id, *snapshot, terminal.active());
        if (!terminal.active() || snapshot->finished) break;

        pollfd input{STDIN_FILENO, POLLIN, 0};
        const auto status = ::poll(&input, 1, 150);
        if (status > 0) {
            char key;
            if (::read(STDIN_FILENO, &key, 1) != 1 || key == 'q') break;
        } else if (status < 0 && errno != EINTR) {
            return 1;
        }
        snapshot = detail::read_snapshot(id);
    } while (running && snapshot);
    return 0;
}

int discover() {
    std::vector<std::string> ids;
    if (detail::private_directory(detail::directory())) {
        for (const auto& entry : detail::fs::directory_iterator(detail::directory()))
            ids.push_back(entry.path().filename().string());
    }
    std::ranges::sort(ids);
    bool found = false;
    for (const auto& id : ids) {
        const auto data = detail::read_snapshot(id);
        if (!data) continue;
        found = true;
        std::cout << id << "  PID " << data->pid << "  " << data->tasks.size()
                  << " tasks  " << (data->finished ? "finished" : "active") << '\n';
    }
    if (!found) std::cout << "No monitored Polyflow taskflows found.\n";
    return 0;
}

void usage(std::ostream& out) {
    out << "Usage: polyflow-monitor --discover | --id <taskflow_id> | --pid <process_pid>\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            usage(std::cout);
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--discover") return discover();
        if (argc == 3 && std::string_view(argv[1]) == "--id" && detail::valid_id(argv[2]))
            return show_taskflow(argv[2]);
        if (argc == 3 && std::string_view(argv[1]) == "--pid") {
            const std::string_view text(argv[2]);
            int pid = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), pid);
            if (error == std::errc{} && end == text.data() + text.size() && pid > 0)
                return show_taskflow("tf_" + std::to_string(pid));
        }
        usage(std::cerr);
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "polyflow-monitor: " << error.what() << '\n';
        return 1;
    }
}
