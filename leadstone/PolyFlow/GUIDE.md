# Polyflow User Guide

## Getting Started

### 1. Basic Task Graph

The [Quick Start](README.md#quick-start) registers two tasks, links them with a
continuation and reads the result from an execution context.

### 2. Process Execution

```cpp
#include "Polyexec.hpp"
#include <iostream>

int main() {
    using namespace polyexec;
    
    auto task = make_typed_process_task("ls", {"-la"});
    
    task.base_->execute({});
    auto result = task.get();
    std::cout << result.stdout_data;
    return 0;
}
```

### 3. Error Handling

```cpp
auto task = make_process_task("risky_command");

RetryPolicy retry;
retry.max_attempts = 3;
retry.initial_delay = std::chrono::milliseconds(100);
retry.backoff_multiplier = 2.0;

task->set_retry_policy(retry);

std::thread t([&task]() {
    task->execute({});
});

auto result = task->wait();
t.join();

if (result.is_success()) {
    std::cout << "Success!\n";
} else {
    std::cerr << "Failed: " << result.error_msg.value_or("unknown") << "\n";
}
```

## Common Patterns

### Fan-Out / Fan-In

```cpp
task_graph graph;

// source, worker1, worker2 and sink are shared_ptr<task_base> with distinct IDs.
for (const auto& task : {source, worker1, worker2, sink})
    graph.add_task(task);

for (const auto& worker : {worker1, worker2}) {
    graph.add_dependency(source->id(), worker->id());
    graph.add_dependency(worker->id(), sink->id());
}

execution_context ctx(std::move(graph), 4);
ctx.run_all();
```

### Pipeline

```cpp
auto stage1 = make_typed_process_task("extract");
auto stage2 = stage1.then([](ProcessResult r) {
    // Transform
    return process(r.stdout_data);
});
auto stage3 = stage2.then([](std::string s) {
    // Load
    return save(s);
});

std::thread t([&stage1]() { stage1.base_->execute({}); });
auto final = stage3.get();
t.join();
```

### Conditional Execution

```cpp
auto check = make_process_task("test", {"-f", "data.txt"});
check->execute({});
auto result = check->wait();

if (result.exit_code == 0) {
    // File exists, proceed
    auto process = make_process_task("process_data");
    // ...
} else {
    // File missing, download
    auto download = make_process_task("download_data");
    // ...
}
```

## Best Practices

### 1. Validate Graphs

```cpp
if (graph.has_cycle()) {
    std::cerr << "Cycle detected in task graph!\n";
    return 1;
}
```

### 2. Set Timeouts

```cpp
task->set_timeout(std::chrono::seconds(30));
```

### 3. Use Priorities

```cpp
critical_task->set_priority(Priority::Critical);
background_task->set_priority(Priority::Background);
```

### 4. Monitor Production

Enable publishing with `ctx.enable_monitoring("example")` before `ctx.run_all()`.

```bash
polyflow-monitor --id example
```

### 5. Handle Cancellation

```cpp
auto task = make_process_task("long_running");

std::thread canceller([&task]() {
    std::this_thread::sleep_for(std::chrono::seconds(10));
    task->cancel();
});

std::thread executor([&task]() {
    task->execute({});
});

auto result = task->wait();

if (result.state == TaskState::Cancelled) {
    std::cout << "Task cancelled\n";
}

canceller.join();
executor.join();
```

## Troubleshooting

### Deadlock Detection

```cpp
if (graph.has_cycle()) {
    std::cerr << "Deadlock: circular dependency detected\n";
}
```

### Task Hangs

- Check for missing dependencies
- Verify timeout settings
- Use monitor to inspect state

### Performance Issues

- Tune worker count: `std::thread::hardware_concurrency()`
- Adjust task granularity (10-100ms per task)
- Use priorities to prevent starvation

### Memory Pressure

- Limit concurrent tasks
- Use resource limits
- Monitor with `polyflow-monitor`

## Advanced Usage

See [Advanced Topics](docs/manual/05_advanced_topics.md) for:
- Custom task types
- Work-stealing internals
- Telemetry integration
- Coroutine integration
- Performance tuning
