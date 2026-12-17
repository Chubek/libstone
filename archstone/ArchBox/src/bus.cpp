#include "runtime.hpp"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include <systemd/sd-bus.h>
#include <systemd/sd-event.h>
#include <systemd/sd-id128.h>
#include <unistd.h>

namespace archbox {
namespace {

constexpr auto interface_name = "org.archbox.Instance1";
constexpr auto name_prefix = "org.archbox.Instance.";
constexpr auto path_prefix = "/org/archbox/Instance/";

void check(int result, const char *operation) {
    if (result < 0)
        throw std::system_error(-result, std::generic_category(), operation);
}

void warn(int result, const char *operation) {
    std::fprintf(stderr, "archbox: D-Bus %s: %s\n", operation,
                 std::generic_category().message(-result).c_str());
}

std::string socket_address(std::string_view path) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string address = "unix:path=";
    for (unsigned char byte : path) {
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') || byte == '/' || byte == '.' ||
            byte == '_' || byte == '-') {
            address += static_cast<char>(byte);
        } else {
            address += '%';
            address += hex[byte >> 4];
            address += hex[byte & 15];
        }
    }
    return address;
}

std::string session_address(const Settings &settings) {
    std::string address = settings.dbus_address;
    if (address.empty()) {
        if (const char *session = std::getenv("DBUS_SESSION_BUS_ADDRESS"); session && *session)
            address = session;
    }
    if (address.empty()) {
        const char *directory = std::getenv("XDG_RUNTIME_DIR");
        if (!directory || directory[0] != '/')
            throw std::runtime_error("D-Bus needs DBUS_SESSION_BUS_ADDRESS or XDG_RUNTIME_DIR");
        return socket_address((fs::path(directory) / "bus").native());
    }

    if (address.find('\0') != std::string::npos)
        throw std::runtime_error("D-Bus address contains NUL");
    // Keep this host-side connection local, including each fallback address.
    std::string_view remaining = address;
    for (;;) {
        if (!remaining.starts_with("unix:"))
            throw std::runtime_error("D-Bus address must use a Unix socket");
        auto separator = remaining.find(';');
        if (separator == std::string_view::npos)
            return address;
        remaining.remove_prefix(separator + 1);
    }
}

} // namespace

struct Bus::State {
    sd_bus *bus = nullptr;
    sd_event *event = nullptr;
    std::string path;
    const char *status = "starting";
    uint32_t pid = 0;
    int32_t exit_code = 0;
    int32_t signal = 0;

    ~State() {
        if (bus) {
            if (sd_bus_get_event(bus))
                sd_bus_detach_event(bus);
            sd_bus_close_unref(bus);
        }
        sd_event_unref(event);
    }

    static int get_status(sd_bus_message *message, void *userdata, sd_bus_error *) {
        const auto &state = *static_cast<const State *>(userdata);
        return sd_bus_reply_method_return(message, "suii", state.status, state.pid,
                                          state.exit_code, state.signal);
    }
};

Bus::Bus(const Settings &settings) {
    if (!settings.dbus)
        return;

    static const sd_bus_vtable vtable[] = {
        SD_BUS_VTABLE_START(0),
        SD_BUS_METHOD_WITH_NAMES("GetStatus", "", "", "suii",
                                SD_BUS_PARAM(state) SD_BUS_PARAM(pid)
                                SD_BUS_PARAM(exit_code) SD_BUS_PARAM(signal),
                                State::get_status, SD_BUS_VTABLE_UNPRIVILEGED),
        SD_BUS_SIGNAL_WITH_NAMES("Started", "u", SD_BUS_PARAM(pid), 0),
        SD_BUS_SIGNAL_WITH_NAMES("Finished", "uii",
                                 SD_BUS_PARAM(pid) SD_BUS_PARAM(exit_code)
                                 SD_BUS_PARAM(signal), 0),
        SD_BUS_VTABLE_END
    };

    auto address = session_address(settings);
    auto state = std::make_unique<State>();
    sd_id128_t id;
    char id_string[SD_ID128_STRING_MAX];
    check(sd_id128_randomize(&id), "generate D-Bus instance ID");
    const std::string instance = "p" + std::to_string(getpid()) + "_" +
                                 sd_id128_to_string(id, id_string);
    const std::string name = name_prefix + instance;
    state->path = path_prefix + instance;

    check(sd_bus_new(&state->bus), "allocate D-Bus connection");
    check(sd_bus_set_address(state->bus, address.c_str()), "configure D-Bus address");
    check(sd_bus_set_bus_client(state->bus, 1), "configure D-Bus client");
    check(sd_bus_negotiate_fds(state->bus, 0), "disable D-Bus file descriptor passing");
    check(sd_bus_set_method_call_timeout(state->bus, 3'000'000), "set D-Bus call timeout");
    check(sd_bus_start(state->bus), "connect to session D-Bus");
    check(sd_bus_add_object_vtable(state->bus, nullptr, state->path.c_str(),
                                   interface_name, vtable, state.get()),
          "register ArchBox D-Bus object");
    check(sd_bus_request_name(state->bus, name.c_str(), 0), "claim ArchBox D-Bus name");
    check(sd_event_new(&state->event), "create D-Bus event loop");
    check(sd_bus_attach_event(state->bus, state->event, 0), "attach D-Bus event loop");
    state_ = state.release();
    // Let sd-event arm its internal epoll sources before the launcher polls fd().
    dispatch();
}

Bus::~Bus() {
    delete state_;
}

int Bus::fd() const noexcept {
    return state_ ? sd_event_get_fd(state_->event) : -1;
}

void Bus::dispatch() {
    if (!state_)
        return;

    // Give the launcher a chance to reap the child even if requests keep arriving.
    for (int i = 0; i < 32; ++i) {
        int result = sd_event_run(state_->event, 0);
        if (result >= 0 && sd_bus_is_open(state_->bus) <= 0)
            result = -ENOTCONN;
        if (result < 0 && result != -EINTR) {
            warn(result, "dispatch");
            delete state_;
            state_ = nullptr;
        }
        if (result <= 0)
            return;
    }
}

void Bus::started(pid_t pid) {
    if (!state_ || state_->pid || pid <= 0)
        return;

    state_->pid = static_cast<uint32_t>(pid);
    state_->status = "running";
    int result = sd_bus_emit_signal(state_->bus, state_->path.c_str(), interface_name,
                                    "Started", "u", state_->pid);
    if (result < 0)
        warn(result, "send Started");
    dispatch();
}

void Bus::finished(int exit_code, int signal) {
    std::unique_ptr<State> state(state_);
    state_ = nullptr;
    if (!state || !state->pid)
        return;

    state->status = "finished";
    state->exit_code = exit_code;
    state->signal = signal;
    int result = sd_bus_emit_signal(state->bus, state->path.c_str(), interface_name,
                                    "Finished", "uii", state->pid,
                                    state->exit_code, state->signal);

    // Let queued output drain without letting a stalled bus hold up process exit.
    using namespace std::chrono;
    const auto deadline = steady_clock::now() + milliseconds(100);
    while (result >= 0) {
        uint64_t queued;
        result = sd_bus_get_n_queued_write(state->bus, &queued);
        if (result < 0 || !queued)
            break;
        auto remaining = duration_cast<microseconds>(deadline - steady_clock::now());
        if (remaining.count() <= 0) {
            result = -ETIMEDOUT;
            break;
        }
        result = sd_event_run(state->event, static_cast<uint64_t>(remaining.count()));
        if (result == -EINTR)
            result = 0;
    }
    if (result < 0)
        warn(result, "send Finished");
}

} // namespace archbox
