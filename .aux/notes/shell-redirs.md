# **Understanding Redirections in the Shell**

Redirections allow you to control where a command's **input** comes from and where its **output** goes. By default:
- **Standard Input (stdin, file descriptor `0`)** → Keyboard input.
- **Standard Output (stdout, file descriptor `1`)** → Terminal screen.
- **Standard Error (stderr, file descriptor `2`)** → Terminal screen (for errors).

Redirections modify these defaults, letting you read from files, write to files, or even discard output.

---

## **1. Basic Redirections**
### **(a) Redirecting Standard Output (`>`)**
- Overwrites a file with the command’s output (or creates the file if it doesn’t exist).
  
  ```sh
  echo "Hello" > output.txt
  ```
  - `output.txt` now contains `"Hello"` (previous content is erased).

### **(b) Appending Output (`>>`)**
- Adds output to the end of a file (instead of overwriting).
  
  ```sh
  echo "World" >> output.txt
  ```
  - `output.txt` now contains:
    ```
    Hello
    World
    ```

### **(c) Redirecting Standard Input (`<`)**
- Reads input from a file instead of the keyboard.
  
  ```sh
  wc -l < input.txt
  ```
  - Counts lines in `input.txt` (instead of waiting for keyboard input).

### **(d) Redirecting Standard Error (`2>`)**
- Sends error messages to a file instead of the terminal.
  
  ```sh
  ls /nonexistent 2> error.log
  ```
  - If `/nonexistent` doesn’t exist, the error message goes to `error.log`.

### **(e) Redirecting Both `stdout` and `stderr`**
- **Option 1:** Separate redirections.
  
  ```sh
  command > output.log 2> error.log
  ```
  - Normal output → `output.log`.
  - Errors → `error.log`.

- **Option 2:** Redirect both to the same file.
  
  ```sh
  command &> combined.log
  ```
  - Or (older syntax):
    ```sh
    command > combined.log 2>&1
    ```
  - Both `stdout` and `stderr` go to `combined.log`.

---

## **2. Advanced Redirections**
### **(a) Discarding Output (`/dev/null`)**
- Send unwanted output to the void (useful for suppressing errors).
  
  ```sh
  command 2> /dev/null  # Silences errors
  command > /dev/null 2>&1  # Silences all output
  ```

### **(b) Here Documents (`<<`)**
- Pass multiline input directly to a command.
  
  ```sh
  cat << EOF
  This is line 1.
  This is line 2.
  EOF
  ```
  - Output:
    ```
    This is line 1.
    This is line 2.
    ```

### **(c) Here Strings (`<<<`)**
- Pass a single string as input.
  
  ```sh
  grep "foo" <<< "foo bar baz"
  ```
  - Output:
    ```
    foo
    ```

### **(d) File Descriptor Manipulation**
- **Duplicate `stdout` (`1>&2` or `>&2`):**
  
  ```sh
  echo "This is an error" 1>&2  # Sends stdout to stderr
  ```
  
- **Swap `stdout` and `stderr` (advanced):**
  
  ```sh
  command 3>&1 1>&2 2>&3
  ```

---

## **3. Common Use Cases**
| Task | Command |
|------|---------|
| Save output to a file | `ls > files.txt` |
| Append output to a file | `echo "New line" >> files.txt` |
| Read input from a file | `sort < unsorted.txt` |
| Hide errors | `rm file.txt 2> /dev/null` |
| Log output & errors | `script.sh &> log.txt` |
| Pipe `stdout` to another command | `ls \| grep "txt"` |
| Pipe `stderr` to another command | `bad-command 2>&1 \| grep "error"` |

---

## **Key Takeaways**
1. **`>`** → Overwrites a file with `stdout`.
2. **`>>`** → Appends `stdout` to a file.
3. **`<`** → Reads `stdin` from a file.
4. **`2>`** → Redirects `stderr`.
5. **`&>`** → Redirects both `stdout` and `stderr`.
6. **`/dev/null`** → Silences output completely.
7. **`<<`** → Multiline input (Here Document).
8. **`<<<`** → Single-line input (Here String).

Redirections are fundamental for scripting and automation, allowing precise control over input/output flows. 🚀