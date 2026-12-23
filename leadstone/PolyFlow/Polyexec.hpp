#pragma once
/*
 * Polyexec.hpp
 *
 * Execution layer for Polyflow: task scheduling, process orchestration,
 * and runtime constraint enforcement.
 *
 * Design principles:
 *   - Header-only
 *   - Zero-cost abstractions where possible
 *   - Explicit error propagation via exceptions
 *   - C++20 concepts for type safety
 */

#include "PolyflowData.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

namespace polyexec {

// ============================================================================
// Error Hierarchy
// ============================================================================

class constraint_violation : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class deadlock_error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class timeout_error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class task_not_found : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// ============================================================================
// Task State Machine
// ============================================================================

enum class TaskState : std::uint8_t {
    Pending,
    Ready,
    Running,
    Blocked,
    Completed,
    Failed,
    Cancelled
};

inline std::string to_string(TaskState s) {
    switch (s) {
        case TaskState::Pending: return "Pending";
        case TaskState::Ready: return "Ready";
        case TaskState::Running: return "Running";
        case TaskState::Blocked: return "Blocked";
        case TaskState::Completed: return "Completed";
        case TaskState::Failed: return "Failed";
        case TaskState::Cancelled: return "Cancelled";
    }
    return "Unknown";
}

// ============================================================================
// Task Priority
// ============================================================================

enum class Priority : std::uint8_t {
    Critical = 0,
    High = 1,
    Normal = 2,
    Low = 3,
    Background = 4
};

// ============================================================================
// Task I/O Model (using zethamem::Value)
// ============================================================================

using TaskInput = std::unordered_map<std::string, zethamem::Value>;
using TaskOutput = std::unordered_map<std::string, zethamem::Value>;

struct TaskResult {
    TaskState state = TaskState::Pending;
    TaskOutput output;
    std::optional<std::string> error_msg;
    int exit_code = 0;
    
    bool is_success() const noexcept {
        return state == TaskState::Completed && exit_code == 0;
    }
};

// ============================================================================
// Task Handle (opaque ID)
// ============================================================================

struct TaskHandle {
    std::uint64_t id = 0;
    
    bool operator==(const TaskHandle& other) const noexcept {
        return id == other.id;
    }
    
    explicit operator bool() const noexcept { return id != 0; }
};

} // namespace polyexec

// Hash specialization for TaskHandle
template<>
struct std::hash<polyexec::TaskHandle> {
    std::size_t operator()(const polyexec::TaskHandle& h) const noexcept {
        return std::hash<std::uint64_t>{}(h.id);
    }
};

namespace polyexec {

// ============================================================================
// POSIX Process Execution
// ============================================================================

struct ProcessResult {
    int exit_code = 0;
    std::string stdout_data;
    std::string stderr_data;
    std::optional<std::string> error_msg;
    
    bool is_success() const noexcept { return exit_code == 0; }
};

struct ResourceLimits {
    std::optional<size_t> max_memory_bytes;
    std::optional<std::chrono::milliseconds> timeout;
    std::optional<int> cpu_affinity;
};

class ProcessBuilder {
    std::string cmd_;
    std::vector<std::string> args_;
    std::unordered_map<std::string, std::string> env_;
    ResourceLimits limits_;

    struct Pipe {
        int read_fd = -1;
        int write_fd = -1;

        static void close_fd(int& fd) {
            if (fd >= 0) ::close(std::exchange(fd, -1));
        }

        bool open() {
            int fds[2];
            if (::pipe2(fds, O_CLOEXEC) == -1) return false;
            read_fd = fds[0];
            write_fd = fds[1];
            // Redirection must work even when the caller closed stdout or stderr.
            if (write_fd <= STDERR_FILENO) {
                write_fd = ::fcntl(fds[1], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
                ::close(fds[1]);
                if (write_fd == -1) return false;
            }
            return ::fcntl(read_fd, F_SETFL, O_NONBLOCK) != -1;
        }

        ~Pipe() {
            close_fd(read_fd);
            close_fd(write_fd);
        }
    };

    struct Child {
        pid_t pid;

        void terminate() const {
            if (::kill(-pid, SIGKILL) == -1) ::kill(pid, SIGKILL);
        }

        ~Child() {
            if (pid <= 0) return;
            terminate();
            while (::waitpid(pid, nullptr, 0) == -1 && errno == EINTR) {}
        }
    };

    static void child_error(const char* message, std::size_t length, int exit_code) {
        ::write(STDERR_FILENO, message, length);
        ::_exit(exit_code);
    }

public:
    ProcessBuilder(std::string cmd) : cmd_(std::move(cmd)) {}
    
    ProcessBuilder& args(std::vector<std::string> a) {
        args_ = std::move(a);
        return *this;
    }
    
    ProcessBuilder& env(std::unordered_map<std::string, std::string> e) {
        env_ = std::move(e);
        return *this;
    }
    
    ProcessBuilder& limits(ResourceLimits l) {
        limits_ = std::move(l);
        return *this;
    }
    
    ProcessResult run(const std::atomic<bool>* cancelled = nullptr) const {
        ProcessResult result;
        auto fail = [&](std::string message) {
            result.exit_code = -1;
            result.error_msg = std::move(message);
        };
        if (cancelled && cancelled->load()) {
            fail("process cancelled");
            return result;
        }
        if (limits_.timeout && *limits_.timeout <= std::chrono::milliseconds::zero()) {
            fail("process timeout exceeded");
            return result;
        }
        if (limits_.cpu_affinity && (*limits_.cpu_affinity < 0 || *limits_.cpu_affinity >= CPU_SETSIZE)) {
            fail("invalid CPU affinity");
            return result;
        }

        // Build argv, envp and the search path before forking from a worker thread.
        std::vector<char*> argv{const_cast<char*>(cmd_.c_str())};
        for (const auto& arg : args_) argv.push_back(const_cast<char*>(arg.c_str()));
        argv.push_back(nullptr);
        std::vector<char*> shell_argv{const_cast<char*>("/bin/sh"), nullptr};
        shell_argv.insert(shell_argv.end(), argv.begin() + 1, argv.end());

        std::vector<std::string> environment;
        std::string search_path = "/bin:/usr/bin";
        for (char** entry = ::environ; *entry; ++entry) {
            const std::string_view value(*entry);
            const auto key = value.substr(0, value.find('='));
            if (env_.contains(std::string(key))) continue;
            environment.emplace_back(value);
            if (key == "PATH") search_path = value.substr(5);
        }
        for (const auto& [key, value] : env_) {
            if (key.empty() || key.find('=') != std::string::npos || key.find('\0') != std::string::npos ||
                value.find('\0') != std::string::npos) {
                fail("invalid environment variable");
                return result;
            }
            environment.push_back(key + "=" + value);
            if (key == "PATH") search_path = value;
        }
        std::vector<char*> envp;
        for (auto& value : environment) envp.push_back(value.data());
        envp.push_back(nullptr);

        std::vector<std::string> paths;
        if (cmd_.empty() || cmd_.find('\0') != std::string::npos ||
            std::any_of(args_.begin(), args_.end(), [](const auto& arg) {
                return arg.find('\0') != std::string::npos;
            })) {
            fail("invalid command or argument");
            return result;
        }
        if (cmd_.find('/') != std::string::npos) {
            paths.push_back(cmd_);
        } else {
            std::size_t start = 0;
            for (;;) {
                const auto end = search_path.find(':', start);
                const auto directory = search_path.substr(start, end - start);
                paths.push_back(directory.empty() ? cmd_ : directory + "/" + cmd_);
                if (end == std::string::npos) break;
                start = end + 1;
            }
        }

        std::array<Pipe, 2> pipes;
        if (!pipes[0].open() || !pipes[1].open()) {
            fail("could not open output pipes");
            return result;
        }

        const auto start = std::chrono::steady_clock::now();
        const pid_t pid = ::fork();
        if (pid == -1) {
            fail("fork() failed");
            return result;
        }

        if (pid == 0) {
            ::close(pipes[0].read_fd);
            ::close(pipes[1].read_fd);
            if (::dup2(pipes[0].write_fd, STDOUT_FILENO) == -1 ||
                ::dup2(pipes[1].write_fd, STDERR_FILENO) == -1)
                ::_exit(126);
            ::close(pipes[0].write_fd);
            ::close(pipes[1].write_fd);
            if (::setpgid(0, 0) == -1)
                child_error("setpgid failed\n", sizeof("setpgid failed\n") - 1, 126);

            if (limits_.max_memory_bytes) {
                rlimit limit{};
                limit.rlim_cur = *limits_.max_memory_bytes;
                limit.rlim_max = *limits_.max_memory_bytes;
                if (::setrlimit(RLIMIT_AS, &limit) == -1)
                    child_error("setrlimit failed\n", sizeof("setrlimit failed\n") - 1, 126);
            }

            if (limits_.cpu_affinity) {
                cpu_set_t set;
                CPU_ZERO(&set);
                CPU_SET(*limits_.cpu_affinity, &set);
                if (::sched_setaffinity(0, sizeof(set), &set) == -1)
                    child_error("sched_setaffinity failed\n", sizeof("sched_setaffinity failed\n") - 1, 126);
            }

            bool denied = false;
            for (const auto& path : paths) {
                ::execve(path.c_str(), argv.data(), envp.data());
                if (errno == ENOEXEC) {
                    shell_argv[1] = const_cast<char*>(path.c_str());
                    ::execve("/bin/sh", shell_argv.data(), envp.data());
                    break;
                }
                if (errno == EACCES) denied = true;
                else if (errno != ENOENT && errno != ENOTDIR) break;
            }
            const int code = !denied && (errno == ENOENT || errno == ENOTDIR) ? 127 : 126;
            child_error("could not execute command\n", sizeof("could not execute command\n") - 1, code);
        }

        Child child{pid};
        ::setpgid(pid, pid); // Close the race with a timeout before the child sets its group.
        for (auto& pipe : pipes) Pipe::close_fd(pipe.write_fd);

        auto drain = [](int& fd, std::string& output, bool exited) {
            char buffer[8192];
            // After exit, collect all buffered bytes without waiting for descendants
            // that may still hold the pipe. Otherwise, check the timeout between batches.
            int budget = 65536;
            if (exited && fd >= 0 && ::ioctl(fd, FIONREAD, &budget) != 0) return false;
            while (fd >= 0 && budget > 0) {
                const auto count = ::read(fd, buffer, std::min(sizeof(buffer), static_cast<std::size_t>(budget)));
                if (count > 0) {
                    output.append(buffer, static_cast<std::size_t>(count));
                    budget -= static_cast<int>(count);
                }
                else if (count == 0) Pipe::close_fd(fd);
                else if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                else if (errno != EINTR) return false;
            }
            return true;
        };

        int status = 0;
        for (;;) {
            if (cancelled && cancelled->load()) {
                fail("process cancelled");
                break;
            }
            if (limits_.timeout && std::chrono::steady_clock::now() - start >= *limits_.timeout) {
                fail("process timeout exceeded");
                break;
            }
            const auto waited = ::waitpid(pid, &status, WNOHANG);
            if (waited == pid) child.pid = -1;
            else if (waited == -1 && errno != EINTR) {
                if (errno == ECHILD) child.pid = -1;
                fail("waitpid() failed");
                break;
            }
            if (!drain(pipes[0].read_fd, result.stdout_data, waited == pid) ||
                !drain(pipes[1].read_fd, result.stderr_data, waited == pid)) {
                fail("could not read process output");
                break;
            }
            if (waited == pid) {
                if (WIFEXITED(status)) result.exit_code = WEXITSTATUS(status);
                else if (WIFSIGNALED(status)) result.exit_code = 128 + WTERMSIG(status);
                else fail("unexpected process status");
                break;
            }
            pollfd fds[]{{pipes[0].read_fd, POLLIN, 0}, {pipes[1].read_fd, POLLIN, 0}};
            if (::poll(fds, 2, 5) == -1 && errno != EINTR) {
                fail("poll() failed");
                break;
            }
        }
        return result;
    }
};

inline ProcessResult run_command_checked(const std::string& cmd, 
                                          const std::vector<std::string>& args = {},
                                          const std::unordered_map<std::string, std::string>& env = {}) {
    return ProcessBuilder(cmd).args(args).env(env).run();
}

// ============================================================================
// Retry Policy
// ============================================================================

struct RetryPolicy {
    int max_attempts = 1;
    std::chrono::milliseconds initial_delay{100};
    double backoff_multiplier = 2.0;
    std::chrono::milliseconds max_delay{30000};
    
    std::chrono::milliseconds delay_for_attempt(int attempt) const {
        if (attempt <= 0 || initial_delay.count() <= 0 || max_delay.count() <= 0 ||
            !std::isfinite(backoff_multiplier) || backoff_multiplier < 0)
            return std::chrono::milliseconds::zero();
        const auto delay = initial_delay.count() *
            std::pow(static_cast<long double>(backoff_multiplier), attempt - 1);
        if (delay >= static_cast<long double>(max_delay.count())) return max_delay;
        return std::chrono::milliseconds(static_cast<std::chrono::milliseconds::rep>(delay));
    }
};

// ============================================================================
// Task Base (abstract)
// ============================================================================

class TaskBase {
protected:
    TaskHandle handle_;
    TaskState state_{TaskState::Pending};
    Priority priority_{Priority::Normal};
    std::optional<std::chrono::milliseconds> timeout_;
    RetryPolicy retry_policy_;
    int attempt_count_{0};
    std::atomic<bool> cancel_requested_{false};
    
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    
    TaskResult result_;
    std::exception_ptr exception_;
    
public:
    TaskBase() {
        static std::atomic<std::uint64_t> next_id{1};
        handle_.id = next_id.fetch_add(1, std::memory_order_relaxed);
    }
    
    virtual ~TaskBase() = default;
    
    TaskHandle handle() const noexcept { return handle_; }
    
    TaskState state() const {
        std::lock_guard lock(mutex_);
        return state_;
    }
    
    void set_priority(Priority p) {
        std::lock_guard lock(mutex_);
        priority_ = p;
    }
    
    Priority priority() const {
        std::lock_guard lock(mutex_);
        return priority_;
    }
    
    void set_timeout(std::chrono::milliseconds t) {
        std::lock_guard lock(mutex_);
        timeout_ = t;
    }
    
    void set_retry_policy(RetryPolicy p) {
        std::lock_guard lock(mutex_);
        retry_policy_ = std::move(p);
    }
    
    virtual void execute(const TaskInput& input) = 0;
    
    void cancel() {
        std::lock_guard lock(mutex_);
        if (state_ == TaskState::Running) {
            cancel_requested_.store(true);
            cv_.notify_all();
        }
        if (state_ == TaskState::Pending || state_ == TaskState::Ready) {
            state_ = TaskState::Cancelled;
            result_.state = TaskState::Cancelled;
            cv_.notify_all();
        }
    }
    
    TaskResult wait() {
        std::unique_lock lock(mutex_);
        cv_.wait(lock, [this] {
            return state_ == TaskState::Completed || 
                   state_ == TaskState::Failed || 
                   state_ == TaskState::Cancelled;
        });
        
        if (exception_) {
            std::rethrow_exception(exception_);
        }
        
        return result_;
    }
    
    std::optional<TaskResult> try_get() {
        std::lock_guard lock(mutex_);
        if (state_ == TaskState::Completed || 
            state_ == TaskState::Failed || 
            state_ == TaskState::Cancelled) {
            return result_;
        }
        return std::nullopt;
    }
    
protected:
    void set_state(TaskState s) {
        std::lock_guard lock(mutex_);
        state_ = s;
        result_.state = s;
        cv_.notify_all();
    }
    
    void set_result(TaskResult r) {
        std::lock_guard lock(mutex_);
        if (cancel_requested_.load()) {
            r.state = TaskState::Cancelled;
            r.exit_code = -1;
            r.error_msg = "task cancelled";
        }
        result_ = std::move(r);
        state_ = result_.state;
        cv_.notify_all();
    }
    
    void set_exception(std::exception_ptr e) {
        std::lock_guard lock(mutex_);
        if (cancel_requested_.load()) {
            state_ = result_.state = TaskState::Cancelled;
            cv_.notify_all();
            return;
        }
        exception_ = e;
        state_ = TaskState::Failed;
        result_.state = TaskState::Failed;
        cv_.notify_all();
    }
};

// ============================================================================
// Process Task
// ============================================================================

class ProcessTask : public TaskBase {
    std::string cmd_;
    std::vector<std::string> args_;
    std::unordered_map<std::string, std::string> env_;
    ResourceLimits limits_;
    
public:
    ProcessTask(std::string cmd, 
                std::vector<std::string> args = {},
                std::unordered_map<std::string, std::string> env = {})
        : cmd_(std::move(cmd)), args_(std::move(args)), env_(std::move(env)) {}
    
    void set_limits(ResourceLimits l) {
        std::lock_guard lock(mutex_);
        limits_ = std::move(l);
    }
    
    void execute(const TaskInput&) override {
        RetryPolicy retry;
        ResourceLimits limits;
        std::optional<std::chrono::milliseconds> timeout;
        {
            std::lock_guard lock(mutex_);
            if (state_ != TaskState::Pending && state_ != TaskState::Ready) return;
            state_ = result_.state = TaskState::Running;
            retry = retry_policy_;
            limits = limits_;
            timeout = timeout_;
        }

        try {
            const auto start = std::chrono::steady_clock::now();
            const auto time_left = [&] {
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - start);
                return *timeout > elapsed ? *timeout - elapsed : std::chrono::milliseconds::zero();
            };
            const int attempts = std::max(1, retry.max_attempts);
            ProcessResult process;
            for (int attempt = 0; attempt < attempts; ++attempt) {
                auto attempt_limits = limits;
                if (timeout) {
                    if (time_left().count() == 0) {
                        process.exit_code = -1;
                        process.error_msg = "task timeout exceeded";
                        break;
                    }
                    attempt_limits.timeout = std::min(limits.timeout.value_or(*timeout), time_left());
                }

                {
                    std::lock_guard lock(mutex_);
                    attempt_count_ = attempt + 1;
                }
                process = ProcessBuilder(cmd_).args(args_).env(env_).limits(attempt_limits).run(&cancel_requested_);
                if (process.is_success() || attempt + 1 == attempts || cancel_requested_.load()) break;

                auto delay = retry.delay_for_attempt(attempt + 1);
                if (timeout) delay = std::min(delay, time_left());
                if (delay > std::chrono::milliseconds::zero()) {
                    std::unique_lock lock(mutex_);
                    cv_.wait_for(lock, delay, [&] { return cancel_requested_.load(); });
                }
                if (cancel_requested_.load()) break;
            }

            TaskResult result;
            result.exit_code = process.exit_code;
            result.output["stdout"] = std::move(process.stdout_data);
            result.output["stderr"] = std::move(process.stderr_data);
            result.state = process.is_success() ? TaskState::Completed : TaskState::Failed;
            if (!process.is_success()) {
                result.error_msg = process.error_msg.value_or(
                    "Process exited with code " + std::to_string(process.exit_code));
            }
            set_result(std::move(result));
        } catch (...) {
            set_exception(std::current_exception());
        }
    }
};

// ============================================================================
// Task Factory
// ============================================================================

inline std::shared_ptr<ProcessTask> make_process_task(
    const std::string& cmd,
    const std::vector<std::string>& args = {},
    const std::unordered_map<std::string, std::string>& env = {}) {
    return std::make_shared<ProcessTask>(cmd, args, env);
}

// ============================================================================
// Typed Task Wrapper (Task<T>)
// ============================================================================

template<typename T>
class Task {
public:
    std::shared_ptr<TaskBase> base_;
    std::function<T(const TaskResult&)> extractor_;
    
    Task(std::shared_ptr<TaskBase> base, std::function<T(const TaskResult&)> extractor)
        : base_(std::move(base)), extractor_(std::move(extractor)) {}
    
    TaskHandle handle() const { return base_->handle(); }
    TaskState state() const { return base_->state(); }
    
    void cancel() { base_->cancel(); }
    
    T get() {
        auto result = base_->wait();
        if (!result.is_success()) {
            throw std::runtime_error(result.error_msg.value_or("Task failed"));
        }
        return extractor_(result);
    }
    
    std::optional<T> try_get() {
        auto result = base_->try_get();
        if (!result || !result->is_success()) {
            return std::nullopt;
        }
        return extractor_(*result);
    }
    
    template<typename Fn>
    auto then(Fn&& fn) -> Task<std::invoke_result_t<Fn, T>> {
        using U = std::invoke_result_t<Fn, T>;
        auto extractor = [previous = extractor_, fn = std::forward<Fn>(fn)](const TaskResult& r) mutable -> U {
            return std::invoke(fn, previous(r));
        };
        return Task<U>(base_, std::move(extractor));
    }
};

// ============================================================================
// Future/Promise (simplified)
// ============================================================================

template<typename T>
class Promise;

template<typename T>
class Future {
    struct deduced_result {};
    std::shared_future<T> future_;
    
    friend class Promise<T>;
    template<typename> friend class Future;
    
    explicit Future(std::shared_future<T> future) : future_(std::move(future)) {}
    
public:
    T get() { return future_.get(); }
    
    bool is_ready() const {
        return future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    
    template<typename U = deduced_result, typename Fn>
    auto then(Fn&& fn) {
        using Result = std::conditional_t<std::is_same_v<U, deduced_result>,
            std::invoke_result_t<Fn, decltype(future_.get())>, U>;
        std::promise<Result> promise;
        Future<Result> result(promise.get_future().share());
        std::thread([f = future_, p = std::move(promise), fn = std::forward<Fn>(fn)]() mutable {
            try {
                if constexpr (std::is_void_v<Result>) {
                    std::invoke(fn, f.get());
                    p.set_value();
                } else {
                    p.set_value(std::invoke(fn, f.get()));
                }
            } catch (...) {
                p.set_exception(std::current_exception());
            }
        }).detach();
        return result;
    }
};

template<typename T>
class Promise {
    std::shared_ptr<std::promise<T>> promise_;
    
public:
    Promise() : promise_(std::make_shared<std::promise<T>>()) {}
    
    Future<T> get_future() {
        return Future<T>(promise_->get_future().share());
    }
    
    void set_value(T value) {
        promise_->set_value(std::move(value));
    }
    
    void set_exception(std::exception_ptr e) {
        promise_->set_exception(e);
    }
};

// ============================================================================
// Convenience: ProcessTask -> Task<ProcessResult>
// ============================================================================

inline Task<ProcessResult> make_typed_process_task(
    const std::string& cmd,
    const std::vector<std::string>& args = {},
    const std::unordered_map<std::string, std::string>& env = {}) {
    
    auto base = make_process_task(cmd, args, env);
    
    auto extractor = [](const TaskResult& r) -> ProcessResult {
        ProcessResult pr;
        pr.exit_code = r.exit_code;
        
        auto it_out = r.output.find("stdout");
        if (it_out != r.output.end() && std::holds_alternative<std::string>(it_out->second)) {
            pr.stdout_data = std::get<std::string>(it_out->second);
        }
        
        auto it_err = r.output.find("stderr");
        if (it_err != r.output.end() && std::holds_alternative<std::string>(it_err->second)) {
            pr.stderr_data = std::get<std::string>(it_err->second);
        }
        
        return pr;
    };
    
    return Task<ProcessResult>(base, extractor);
}

} // namespace polyexec
