The `env(1)` utility in Unix systems is used to run a command in a modified environment, enabling the user to set or override environment variables temporarily for the duration of the command's execution. Emulating this functionality in Ruby involves manipulating the `ENV` hash, which represents the current process's environment variables.

### Ruby's `ENV` Hash
- Ruby provides the `ENV` hash as an interface for accessing and modifying environment variables.
- Keys in the `ENV` hash are strings, and values are the corresponding environment variable values.

To emulate `env(1)`, you can temporarily modify environment variables within a Ruby script, execute a command, and restore the original environment afterward.

---

### Example: Emulating `env(1)` in Ruby

```ruby name=emulate_env.rb
def emulate_env( command, env_vars = {} )
  # Store original environment variables
  original_env = ENV.to_h

  # Apply new environment variables
  env_vars.each { |key, value| ENV[key] = value }

  begin
    # Execute the command
    system command
  ensure
    # Restore original environment variables
    ENV.clear
    original_env.each { |key, value| ENV[key] = value }
  end
end

# Example Usage
emulate_env "echo $MY_VAR", { "MY_VAR" => "Hello, World" }
```

---

### Explanation of the Code

1. **Backup the Original Environment**:
   - Use `ENV.to_h` to make a copy of the current environment variables before modifying them.

2. **Modify the Environment**:
   - Iterate over the `env_vars` hash and update the `ENV` hash with the new values.

3. **Execute the Command**:
   - Use `system` to execute the command in the modified environment. The `system` method runs the command in a subshell, allowing environment variables to be passed temporarily.

4. **Restore the Original Environment**:
   - After the command executes (or if an exception occurs), clear the `ENV` hash and restore the original environment variables.

---

### Example Output

Running the script:
```bash
ruby emulate_env.rb
```

Expected Output:
```
Hello, World
```

---

### Alternative: Using `Process.spawn`

You can achieve the same functionality using `Process.spawn`, which allows passing environment variables directly:

```ruby name=spawn_env.rb
def emulate_env_with_spawn( command, env_vars = {} )
  Process.spawn env_vars, command
end

# Example Usage
emulate_env_with_spawn "echo $MY_VAR", { "MY_VAR" => "Hello, World" }
```

---

### Comparison: `system` vs `Process.spawn`

| **Method**       | **Behavior**                                                                 |
|-------------------|-----------------------------------------------------------------------------|
| `system`          | Executes the command in a modified shell environment, easy to restore `ENV`.|
| `Process.spawn`   | Allows specifying environment variables for the command without modifying `ENV`.|

---

### Additional Notes

1. **Security**:
   - Be cautious when modifying environment variables, especially with untrusted input, to avoid security risks like command injection.

2. **Temporary Environment**:
   - The modifications to `ENV` are scoped to the Ruby process. Once the Ruby process exits, changes to `ENV` are discarded.

3. **Error Handling**:
   - Ensure proper error handling (e.g., using `begin...ensure`) to restore the original environment in case of exceptions.

---

### Use Cases
- Testing scripts with different environment variables.
- Running commands in isolated environments.
- Building tools that mimic `env(1)` for automation or system management tasks.