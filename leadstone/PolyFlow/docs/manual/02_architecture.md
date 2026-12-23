# Architecture

## Overview

Polyflow consists of three layers:

1. **Graph Layer** (Grafitt): DAG storage, topological sorting, cycle detection
2. **Orchestration Layer** (Polyflow.hpp): Task graph, scheduler, execution context
3. **Execution Layer** (Polyexec.hpp): Process tasks, typed wrappers, retry policies

## Component Diagram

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

## Task Lifecycle

```
Pending → Ready → Running → Completed
                          ↘ Failed
                          ↘ Cancelled
```

### State Transitions

- **Pending**: Task created, dependencies not satisfied
- **Ready**: All dependencies completed, eligible for scheduling
- **Running**: Executing on a worker thread
- **Completed**: Execution succeeded
- **Failed**: The callback threw or exceeded its timeout
- **Cancelled**: The task was cancelled explicitly or a prerequisite did not complete successfully

## Scheduler Architecture

### Work-Stealing Deques

Each worker has a local deque per priority:

- **Local push/pop**: LIFO (stack-like) for cache locality
- **Remote steal**: FIFO (queue-like) for load balancing

```
Worker 0:  [T1, T2, T3] ← local LIFO
Worker 1:  [T4, T5]     ← steal from Worker 0 (FIFO)
Worker 2:  []           ← idle, steal from others
```

### Priority Scheduling

Tasks are prioritized:

- **Critical** (0): System-critical tasks
- **High** (1): User-facing operations
- **Normal** (2): Default priority
- **Low** (3): Background processing
- **Background** (4): Lowest priority

Each worker selects higher-priority tasks first from the deque group it checks.
Workers prefer local work, so priorities do not impose a global execution order.

## Dependency Resolution

### Topological Sorting

Before execution, `task_graph::schedule()` validates the dependency edges stored
in Grafitt and returns a topological ordering:

```cpp
auto order = graph.schedule();
```

This ensures tasks execute in dependency order.

### Cycle Detection

Graphs are validated before execution:

```cpp
if (graph.has_cycle()) {
    throw polyflow::scheduling_error("Cycle detected in task graph");
}
```

## Process Execution

### ProcessBuilder

External commands are executed via `ProcessBuilder`:

```cpp
auto result = ProcessBuilder("echo")
    .args({"hello"})
    .env({{"VAR", "value"}})
    .limits(ResourceLimits{.timeout = 5s})
    .run();
```

### Resource Limits

- **Memory**: Max memory allocation
- **Timeout**: Execution time limit
- **CPU affinity**: Pin to specific cores

## Type System

### Task I/O

Tasks use `zethamem::Value` for typed I/O:

```cpp
using TaskInput = std::unordered_map<std::string, zethamem::Value>;
using TaskOutput = std::unordered_map<std::string, zethamem::Value>;
```

Values support:
- `int64_t`
- `double`
- `bool`
- `std::string`

### Typed Task Wrappers

`Task<T>` provides type-safe result retrieval:

```cpp
Task<ProcessResult> task = make_typed_process_task("echo", {"hello"});
ProcessResult result = task.get(); // blocking
```

## Monitoring Architecture

Call `execution_context::enable_monitoring()` before `run_all()` to publish task
states. A separate thread refreshes the snapshot about every 100 ms while tasks
run. The publisher replaces the snapshot atomically so multiple monitors can read
it independently. It lives under `/tmp/polyflow-<uid>/<id>/` until the context is
destroyed. The monitor displays task names, states, totals, and whether the run
has finished.

## Error Propagation

Exceptions propagate through dependency chains:

```
Task A fails → Task B (depends on A) → Cancelled
```

Retry policies allow transient failures to recover.

## Concurrency Model

- **Thread-safe task state**: Tasks can be waited on or cancelled from other threads
- **Work-stealing**: Workers use synchronized priority queues; ties are handled LIFO locally and FIFO when stolen
- **Cooperative cancellation**: Tasks check cancellation tokens
- **Graph setup**: Configure the graph and task dependencies before running it

## Performance Considerations

- **PERF(codex)**: Deferred optimizations marked in code
- **Cache locality**: LIFO local deque improves cache hits
- **Minimal locking**: Per-worker deques reduce contention
- **Batch telemetry**: Monitor events are batched to reduce overhead
