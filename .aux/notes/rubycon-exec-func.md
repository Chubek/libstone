### Understanding `exec` in Ruby

The `exec` function in Ruby is used to **replace the current process** with a new process that executes a specified command. Unlike methods such as `system`, `exec` does not return control to the calling Ruby program after executing the command. Once `exec` is called, the current Ruby process ceases to exist, and the new process takes over.

`exec` is part of Ruby's `Kernel` module and can be used globally without requiring explicit namespacing.

---

### Key Characteristics of `exec`

1. **Process Replacement**:
   - `exec` replaces the current process entirely. The Ruby interpreter stops running, and the command executed by `exec` becomes the active process.
   - No Ruby code after the `exec` call will execute.

2. **No Return**:
   - If `exec` successfully executes a command, it does not return control to the Ruby program. Instead, the current process is replaced.
   - If an error occurs (e.g., the command does not exist), an exception is raised.

3. **Command Execution**:
   - The command passed to `exec` is executed using the operating system's shell environment.
- You can pass arguments directly or use shell features like pipes and redirects.

---

### Syntax

```ruby
exec( command, arg1, arg2, ... )
```

### Examples

#### Example 1: Simple Command Execution
```ruby
exec "ls -l"
```
- This replaces the Ruby process with the `ls -l` command. The Ruby script stops running, and the output of `ls -l` is displayed.

#### Example 2: Executing a Command with Arguments
```ruby
exec "echo", "Hello, World!"
```
- This executes the `echo` command with `"Hello, World!"` as an argument.

#### Example 3: Using Shell Features
```ruby
exec "ls | grep ruby"
```
- This uses shell features (pipe) to filter the `ls` output for files containing "ruby".

#### Example 4: Handling Errors
```ruby
begin
exec "non_existent_command"
rescue Errno::ENOENT => e
puts "Command failed: #{e.message}"
end
```
- If the command doesn't exist, an exception (`Errno::ENOENT`) is raised.

---

### Comparison with Other Methods

| **Method**   | **Behavior**                                                                 | **Returns Control** | **Process Behavior**                |
|--------------|------------------------------------------------------------------------------|---------------------|-------------------------------------|
| `exec`       | Replaces the current process with the command                               | No                  | Current process is replaced         |
| `system`     | Executes the command in a subshell and returns control to the Ruby program  | Yes                 | Current process remains intact      |
| backticks `` | Executes the command in a subshell and captures the output                 | Yes                 | Current process remains intact      |
| `%x`         | Executes the command in a subshell and captures the output (like backticks) | Yes                 | Current process remains intact      |

---

### Key Notes

1. **Environment Variables**:
   - You can set environment variables before calling `exec`.
   ```ruby
   ENV["GREETING"] = "Hello"
   exec "echo $GREETING"
   ```

2. **Pipes and Redirection**:
   - Shell features like pipes (`|`) and redirection (`>`, `<`) can be used in the command string.

3. **Non-Returning Nature**:
   - Use `system` or backticks if you need the Ruby script to continue executing after running a command.

4. **Security**:
   - Avoid passing untrusted input directly to `exec`, as it may lead to command injection vulnerabilities.

---

### Use Cases

1. **Running External Commands**:
   - Useful when you need to completely hand over control to another process (e.g., launching another application).

2. **Process Replacement**:
   - Suitable for writing process supervisors or daemons that replace themselves with another program.

---

### Execution Instructions

1. Save the Ruby script containing `exec` calls in a file, e.g., `exec_example.rb`.
2. Run the script using `ruby(1)`:
   ```bash
   ruby exec_example.rb
   ```
3. Observe that the script halts after the `exec` call, and the specified command is executed.