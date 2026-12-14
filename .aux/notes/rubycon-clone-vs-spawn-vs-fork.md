### Comparisons

#### Compare `Process.fork` w/ `Process.spawn`

| Feature/Aspect                | `Process.fork`                             | `Process.spawn`                          |
|-------------------------------|--------------------------------------------|------------------------------------------|
| **Purpose**                   | Creates a child process as a copy of the current process. | Starts a new process entirely, with a specified program/executable. |
| **Execution Scope**           | Copies the current Ruby process and its environment. | Executes an external command or program. |
| **Control**                   | Parent and child processes continue executing the same code but independently. | Parent process does not share execution; the external program runs separately. |
| **Use Case**                  | Useful for parallel execution within Ruby, such as background tasks or multi-threading alternatives. | Useful for launching external programs or scripts. |
| **Resource Management**       | Shares memory with the parent process (copy-on-write mechanism). | Loads a new program, allocating separate memory space. |
| **Complexity**                | Relatively simple, but requires careful management of parent-child communication. | More complex due to additional options for environment, file descriptors, etc. |
| **Return**                    | Returns `nil` in the child process and the child PID in the parent process. | Returns the PID of the spawned process. |
| **Examples**                  | `pid = Process.fork { puts "Child process" }` | `pid = Process.spawn("ls -la")` |
| **Termination Handling**      | Requires explicit handling for child process termination (`Process.wait`). | Can use `Process.wait` or `Process.detach` to manage termination. |
| **Environment Variables**     | Shares the same environment as the parent process. | Allows modification of environment variables before spawning. |

---

#### Compare `Process.clone` w/ `Process.spawn`

| Feature/Aspect                | `Process.clone`                            | `Process.spawn`                          |
|-------------------------------|--------------------------------------------|------------------------------------------|
| **Purpose**                   | Creates a clone of the current process with shared resources. | Starts a new process entirely, with a specified program/executable. |
| **Execution Scope**           | Clones the current Ruby process but shares resources like file descriptors and memory. | Executes an external command or program. |
| **Control**                   | Parent and cloned processes share more execution context and resources than `fork`. | External program runs independently of the parent process. |
| **Use Case**                  | Suitable for creating processes with shared resources, useful in special scenarios like debugging or IPC. | Ideal for launching external programs or commands. |
| **Resource Management**       | Shares resources more explicitly than `fork`. | Allocates new resources for the spawned process. |
| **Complexity**                | Can be more complex due to shared resources. | More complex due to configuration options for environment, file descriptors, etc. |
| **Return**                    | PID or `nil`, depending on implementation and platform. | Returns the PID of the spawned process. |
| **Examples**                  | Depends on specific Ruby implementation and OS support. | `pid = Process.spawn("echo Hello")` |
| **Termination Handling**      | Requires explicit handling for cloned process termination. | Can use `Process.wait` or `Process.detach` for termination. |
| **Environment Variables**     | Shares parent environment and resources. | Allows modification of environment variables before spawning. |

---

#### Compare `Process.fork` w/ `Process.clone`

| Feature/Aspect                | `Process.fork`                             | `Process.clone`                          |
|-------------------------------|--------------------------------------------|------------------------------------------|
| **Purpose**                   | Creates a child process as a copy of the current process. | Creates a clone of the current process with shared resources. |
| **Execution Scope**           | Child process starts as an independent copy of the parent process. | Cloned process shares more resources with the parent process. |
| **Control**                   | Parent and child execute independently after the fork. | Parent and clone share resources more explicitly, but still execute independently. |
| **Use Case**                  | Parallel execution or task splitting within Ruby. | Specialized use cases requiring shared resources between processes. |
| **Resource Management**       | Shares memory using copy-on-write mechanism. | Shares memory and resources explicitly. |
| **Complexity**                | Requires managing parent-child communication. | More complex due to shared resources. |
| **Return**                    | Returns `nil` in the child process and the child PID in the parent process. | PID or `nil`, depending on implementation and platform. |
| **Examples**                  | `pid = Process.fork { puts "Child process" }` | Depends on Ruby implementation; less commonly used or supported. |
| **Termination Handling**      | Requires explicit handling for child process termination (`Process.wait`). | Requires explicit handling for cloned process termination. |
| **Environment Variables**     | Shares the same environment as the parent process. | Shares parent environment and more resources explicitly. |

---

### Summary
- Use `Process.fork` for Ruby-specific parallel processing where child processes are independent but share the environment.
- Use `Process.spawn` for executing external commands or programs, with more control over environment and resources.
- `Process.clone` is less commonly used, primarily for scenarios requiring shared resources between parent and child processes.