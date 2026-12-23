# Polyflow

**Polyflow** is a modern C++20 header-only library for graph-based task concurrency.

## Features

- **Task Graph Orchestration**: Define task dependencies as a directed acyclic graph (DAG)
- **Work-Stealing Scheduler**: Efficient multi-threaded execution with LIFO local / FIFO steal semantics
- **Process Integration**: Execute external processes as tasks with resource limits and retry policies
- **Type-Safe I/O**: Strongly-typed task inputs and outputs using ZethaMEM values
- **Real-Time Monitoring**: Standalone TUI monitor for observing live taskflow execution
- **Cancellation & Timeouts**: Cooperative cancellation and timeout enforcement
- **Continuation Chaining**: Compose tasks with `.then()` for functional-style pipelines

## Quick Start

```cpp
#include "Polyflow.hpp"
int main() {
    using namespace polyflow;
    task_graph graph;
    auto seed = std::make_shared<task_base>(1, task_metadata{"seed"},
        [](cancellation_token&) -> zethamem::Value { return std::int64_t{21}; });
    auto doubled = seed->then(2, task_metadata{"double"},
        [](const zethamem::Value& input, cancellation_token&) -> zethamem::Value {
            return std::get<std::int64_t>(input) * 2;
        });
    graph.add_task(seed);
    graph.add_task(doubled);

    execution_context ctx(std::move(graph), 4);
    ctx.run_all();
    return std::get<std::int64_t>(ctx.wait(2)) == 42 ? 0 : 1;
}
```

## Installation

Polyflow is header-only. Include the headers from the checkout, keeping `third_party/`
alongside them, or [install with CMake](INSTALL.md).

```cpp
#include "Polyflow.hpp"
#include "Polyexec.hpp"
```

Or use CMake:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Process Tasks

```cpp
using namespace polyexec;

auto task = make_typed_process_task("echo", {"hello"});

std::thread t([&task]() {
    task.base_->execute({});
});

auto result = task.get();
std::cout << result.stdout_data; // "hello\n"

t.join();
```

## Retry Policies

```cpp
auto task = make_process_task("curl", {"https://api.example.com"});

RetryPolicy retry;
retry.max_attempts = 5;
retry.initial_delay = std::chrono::milliseconds(100);
retry.backoff_multiplier = 2.0;

task->set_retry_policy(retry);
```

## Continuation Chaining

```cpp
auto task = make_typed_process_task("cat", {"/etc/hostname"});

auto upper = task.then([](ProcessResult pr) -> std::string {
    std::string s = pr.stdout_data;
    std::transform(s.begin(), s.end(), s.begin(), ::toupper);
    return s;
});

std::thread t([&task]() { task.base_->execute({}); });
std::cout << upper.get();
t.join();
```

## Monitoring

Call `ctx.enable_monitoring("example")` before `ctx.run_all()` to publish
task-state snapshots for the lifetime of the execution context.

```bash
# Terminal 1: Run your application
./my_polyflow_app

# Terminal 2: Monitor live execution
polyflow-monitor --id example

# Or discover all active taskflows
polyflow-monitor --discover
```

## Documentation

- [Introduction](docs/manual/01_introduction.md)
- [Architecture](docs/manual/02_architecture.md)
- [API Reference](docs/manual/03_api_reference.md)
- [Examples](docs/manual/04_examples.md)
- [Advanced Topics](docs/manual/05_advanced_topics.md)

## Requirements

- Linux, POSIX threads, and a C++20 compiler and standard library
- CMake 3.20+ for building the monitor, tests, or installing

## Testing

```bash
ctest --test-dir build --output-on-failure
```

## Architecture

```
┌─────────────────────────────────────────┐
│         Application Code                │
└─────────────────┬───────────────────────┘
                  │
        ┌─────────▼─────────┐
        │   Polyflow.hpp    │  ← Task graph, scheduler
        │   Polyexec.hpp    │  ← Process tasks, typed I/O
        └─────────┬─────────┘
                  │
    ┌─────────────┼─────────────┐
    │             │             │
┌───▼────┐  ┌────▼─────┐  ┌───▼────┐
│Grafitt │  │ ZethaMEM │  │ IPCtk  │
│  DAG   │  │  Values  │  │  IPC   │
└────────┘  └──────────┘  └────────┘
```

## Components

- **Polyflow.hpp**: Main orchestration layer (task graph, scheduler, execution context)
- **Polyexec.hpp**: Execution layer (process tasks, typed wrappers, retry policies)
- **polyflow-monitor**: Standalone TUI monitor for real-time observation
- **Grafitt**: Graph storage and topological algorithms
- **ZethaMEM**: Typed value model for task I/O
- **IPCtk**: Optional IPC and scheduling integration

Vendored libraries and their licenses are under `third_party/`. Each dependency
has one source tree; DSLUtils is shared as `third_party/DSLUtils.hpp`.

## License

See [LICENSE](LICENSE) file for details.

## Contributing

Contributions welcome! Please ensure:
- Code compiles with C++20
- Tests pass (`ctest --test-dir build --output-on-failure`)
- Documentation updated
- Follows existing code style
