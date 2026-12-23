#ifdef NDEBUG
#undef NDEBUG
#endif

#include "Polyexec.hpp"
#include <iostream>
#include <cassert>

int main() {
    using namespace polyexec;
    
    std::cout << "=== Polyexec Stage 1.2 Validation ===\n\n";
    
    // Test 1: Basic process task
    std::cout << "[1] Basic process task (echo)...\n";
    auto task1 = make_typed_process_task("echo", {"hello"});
    
    // Execute in background thread
    std::thread t1([&task1]() {
        task1.base_->execute({});
    });
    
    auto result1 = task1.get();
    t1.join();
    
    assert(result1.exit_code == 0);
    assert(result1.stdout_data.find("hello") != std::string::npos);
    std::cout << "    ✓ stdout: " << result1.stdout_data;
    
    // Test 2: Retry policy
    std::cout << "[2] Retry policy (failing command)...\n";
    auto task2 = make_process_task("false");
    RetryPolicy retry;
    retry.max_attempts = 3;
    retry.initial_delay = std::chrono::milliseconds(10);
    task2->set_retry_policy(retry);
    
    std::thread t2([&task2]() {
        task2->execute({});
    });
    
    auto result2 = task2->wait();
    t2.join();
    
    assert(result2.state == TaskState::Failed);
    std::cout << "    ✓ Failed after retries as expected\n";
    
    // Test 3: Cancellation
    std::cout << "[3] Task cancellation...\n";
    auto task3 = make_process_task("sleep", {"10"});
    task3->cancel();
    assert(task3->state() == TaskState::Cancelled);
    std::cout << "    ✓ Cancelled before execution\n";
    
    // Test 4: Priority
    std::cout << "[4] Priority setting...\n";
    auto task4 = make_process_task("echo", {"test"});
    task4->set_priority(Priority::High);
    assert(task4->priority() == Priority::High);
    std::cout << "    ✓ Priority set to High\n";
    
    // Test 5: Future/Promise
    std::cout << "[5] Future/Promise async...\n";
    Promise<int> promise;
    auto future = promise.get_future();
    
    std::thread t5([&promise]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        promise.set_value(42);
    });
    
    int value = future.get();
    t5.join();
    assert(value == 42);
    std::cout << "    ✓ Future resolved with value: " << value << "\n";
    
    // Test 6: Continuation chaining
    std::cout << "[6] Continuation chaining (.then)...\n";
    auto task6 = make_typed_process_task("echo", {"world"});
    
    std::thread t6([&task6]() {
        task6.base_->execute({});
    });
    
    auto chained = task6.then([](ProcessResult pr) -> std::string {
        return "Processed: " + pr.stdout_data;
    });
    
    auto final_result = chained.get();
    t6.join();
    
    assert(final_result.find("Processed:") != std::string::npos);
    assert(final_result.find("world") != std::string::npos);
    std::cout << "    ✓ Chained result: " << final_result;
    
    using namespace std::chrono_literals;
    const auto separate = run_command_checked("sh", {"-c", "printf out; printf err >&2"});
    assert(separate.is_success() && separate.stdout_data == "out" && separate.stderr_data == "err");
    const auto large = run_command_checked("sh", {"-c", "head -c 262144 /dev/zero; head -c 262144 /dev/zero >&2"});
    assert(large.is_success() && large.stdout_data.size() == 262144 && large.stderr_data.size() == 262144);
    const auto signalled = run_command_checked("sh", {"-c", "kill -TERM $$"});
    assert(!signalled.is_success() && signalled.exit_code == 128 + SIGTERM);
    assert(run_command_checked("polyflow-command-that-does-not-exist").exit_code == 127);
    assert(run_command_checked("sh", {"-c", "printf '%s' \"$POLYFLOW_TEST_VALUE\""},
                               {{"POLYFLOW_TEST_VALUE", "a value"}}).stdout_data == "a value");

    auto timed = make_process_task("sleep", {"5"});
    timed->set_timeout(25ms);
    timed->execute({});
    assert(timed->wait().state == TaskState::Failed);
    assert(timed->wait().error_msg->find("timeout") != std::string::npos);

    auto running = make_process_task("sleep", {"5"});
    std::jthread execution([&] { running->execute({}); });
    while (running->state() == TaskState::Pending) std::this_thread::yield();
    running->cancel();
    assert(running->wait().state == TaskState::Cancelled);
    execution.join();
    running->execute({});
    assert(running->state() == TaskState::Cancelled);

    auto temporary_chain = make_typed_process_task("echo", {"chain"})
        .then([](ProcessResult result) { return result.stdout_data; })
        .then([](std::string value) { return value.size(); });
    temporary_chain.base_->execute({});
    assert(temporary_chain.get() == 6);

    auto abandoned = [] {
        Promise<int> source;
        return source.get_future().then([](int number) { return number + 1; });
    }();
    try {
        abandoned.get();
        assert(false);
    } catch (const std::future_error& error) {
        assert(error.code() == std::future_errc::broken_promise);
    }

    retry.initial_delay = 100ms;
    retry.backoff_multiplier = 1.5;
    assert(retry.delay_for_attempt(2) == 150ms);
    assert(retry.delay_for_attempt(100000) == retry.max_delay);

    std::cout << "\n=== All Polyexec tests passed ===\n";
    return 0;
}
