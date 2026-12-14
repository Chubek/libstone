### Multithreading in Ruby

Multithreading allows a Ruby program to run multiple threads concurrently within a single process. Each thread executes independently, sharing memory and resources with other threads in the process.

#### Key Characteristics

- **Global Interpreter Lock (GIL)**: MRI (Matz's Ruby Interpreter), the standard Ruby implementation, uses a GIL. This means only one thread can execute Ruby code at any given time. While threads are concurrent, they are not parallel in terms of execution in MRI.
- **Thread Class**: Ruby provides a `Thread` class to create and manage threads.
- **Shared Memory**: Threads within a process share memory, making data sharing between threads easier but requiring synchronization mechanisms to avoid race conditions.

#### Example: Creating Threads
```ruby
threads = []

5.times do |i|
  threads << Thread.new do
    puts "Thread #{i} is running"
    sleep 1
  end
end

threads.each(&:join) # Wait for all threads to complete
```

#### Synchronization
To safely share data between threads, Ruby provides synchronization primitives like `Mutex`.

```ruby
mutex = Mutex.new
counter = 0

threads = 10.times.map do
  Thread.new do
    mutex.synchronize do
      counter += 1
    end
  end
end

threads.each(&:join)
puts "Counter: #{counter}"
```

### Multiprocessing in Ruby

Multiprocessing involves creating multiple processes that run independently. Each process has its own memory space, avoiding the GIL limitation entirely.

#### Key Characteristics

- **Parallel Execution**: Processes execute independently and can run in parallel on multi-core CPUs.
- **Fork**: Ruby supports forking processes using the `Process.fork` method.
- **Interprocess Communication (IPC)**: Processes don't share memory, so communication between them requires IPC mechanisms such as pipes, sockets, or shared files.

#### Example: Using `Process.fork`
```ruby
pid = Process.fork do
puts "Child process: PID #{Process.pid}"
exit
end

puts "Parent process: PID #{Process.pid}"
Process.wait(pid) # Wait for the child process to complete
```

#### Example: Parallel Processing with `Parallel` Gem
The `Parallel` gem simplifies parallel execution across multiple processes.

```ruby
require 'parallel'

results = Parallel.map([1, 2, 3, 4]) do |item|
item * 2
end

puts results.inspect
```

### Comparison: Multithreading vs. Multiprocessing

| **Aspect**            | **Multithreading**                            | **Multiprocessing**                         |
|-----------------------|-----------------------------------------------|--------------------------------------------|
| **Concurrency**       | Concurrent but not parallel in MRI            | True parallelism                           |
| **Resource Sharing**  | Threads share memory                         | Processes have separate memory spaces      |
| **Overhead**          | Lightweight                                 | Higher overhead due to separate processes  |
| **Use Case**          | I/O-bound tasks                             | CPU-bound tasks                            |

### Recommendations

- Use **multithreading** for I/O-bound tasks (e.g., network requests) since the GIL won't be a bottleneck.
- Use **multiprocessing** for CPU-bound tasks where parallelism is required.
- Consider third-party gems like `Celluloid` or `Parallel` for higher-level abstractions of concurrency.

### Caution

- Shared resources in multithreading require careful synchronization to prevent race conditions.
- Multiprocessing creates overhead due to process management and IPC complexity.