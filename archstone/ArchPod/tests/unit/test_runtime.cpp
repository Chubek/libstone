#include "runtime/container.hpp"
#include "runtime/process.hpp"
#include "util/file.hpp"
#include <nlohmann/json.hpp>
#include <cassert>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sys/time.h>
#include <sys/wait.h>
#include <cerrno>
#include <unistd.h>

namespace {
volatile sig_atomic_t interrupted = 0;
void handle_alarm(int) { interrupted = 1; }
}

int main() {
    using namespace dompod;
    auto tmp = util::temp_directory();
    assert(!tmp.empty());
    auto run_root = tmp + "/run";
    assert(setenv("DOMPOD_RUN_ROOT", run_root.c_str(), 1) == 0);
    assert(util::write_file(run_root + "/marker", "keep") == 0);
    for (const auto &id : {std::string{}, std::string("."), std::string(".."),
                           std::string("../escape"), std::string("bad\0suffix", 10)}) {
        runtime::ContainerSpec spec;
        spec.id = id;
        runtime::Container container(spec);
        assert(container.create() < 0);
        assert(container.delete_container(true) < 0);
        assert(util::read_file(run_root + "/marker") == "keep");
    }
    // Invalid IDs must not rehydrate state outside the runtime directory.
    assert(util::write_file(tmp + "/escape/state.json", "{\"status\":2,\"pid\":123}") == 0);
    runtime::ContainerSpec escaped;
    escaped.id = "../escape";
    runtime::Container invalid(escaped);
    assert(invalid.state() == runtime::ContainerState::Creating && invalid.pid() == 0);

    // A persistence error must not report a successfully created container.
    assert(setenv("DOMPOD_RUN_ROOT", (run_root + "/marker").c_str(), 1) == 0);
    runtime::ContainerSpec spec;
    spec.id = "valid";
    runtime::Container unwritable(spec);
    assert(unwritable.create() < 0);
    assert(unwritable.state() == runtime::ContainerState::Creating);
    assert(setenv("DOMPOD_RUN_ROOT", run_root.c_str(), 1) == 0);
    runtime::Container valid(spec);
    assert(valid.create() == 0);
    runtime::Container restored(spec);
    assert(restored.state() == runtime::ContainerState::Created);
    assert(valid.delete_container() == 0);

    spec.command = {"/bin/sleep", "5"};
    runtime::Container failed_start(spec);
    assert(failed_start.create() == 0);
    assert(util::remove_file(run_root + "/valid/state.json") == 0);
    assert(util::create_directory(run_root + "/valid/state.json") == 0);
    assert(failed_start.start() < 0);
    assert(failed_start.state() == runtime::ContainerState::Created);
    assert(failed_start.pid() == 0);
    assert(waitpid(-1, nullptr, WNOHANG) == -1 && errno == ECHILD);
    assert(failed_start.delete_container() == 0);

    runtime::Container lifecycle(spec);
    assert(lifecycle.create() == 0 && lifecycle.start() == 0);
    assert(lifecycle.stop() == 0);
    assert(lifecycle.pid() == 0 && lifecycle.state() == runtime::ContainerState::Stopped);
    assert(lifecycle.delete_container() == 0);

    struct sigaction action{}, previous{};
    action.sa_handler = handle_alarm;
    sigemptyset(&action.sa_mask);
    assert(sigaction(SIGALRM, &action, &previous) == 0);
    runtime::ProcessSpec process_spec;
    process_spec.args = {"/bin/sh", "-c", "sleep 0.2; exit 7"};
    runtime::ProcessRunner process(process_spec);
    assert(process.run() == 0);
    itimerval timer{};
    timer.it_value.tv_usec = 20000;
    assert(setitimer(ITIMER_REAL, &timer, nullptr) == 0);
    int result = process.wait();
    assert(interrupted && result == 7);
    assert(process.wait() < 0);
    assert(sigaction(SIGALRM, &previous, nullptr) == 0);
    std::filesystem::remove_all(tmp);
    std::cout << "test_runtime: PASSED\n";
}
