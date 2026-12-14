Here’s a summarized table of the **ncurses low-level terminfo functions and variables** from the manpage, with explanations:

---

### **Terminfo Functions Overview**

| **Function**           | **Description** |
|------------------------|----------------|
| **`setupterm`**        | Initializes terminfo database for a terminal type. Uses `TERM` if `term` is `NULL`. Returns `OK`/`ERR` and sets error status in `errret`. |
| **`set_curterm`**      | Sets the current terminal (`cur_term`) to `nterm` and updates terminfo variables. Returns the old terminal. |
| **`del_curterm`**      | Frees memory for a terminal description (`oterm`). Invalidates `cur_term` if freed. |
| **`restartterm`**      | Reinitializes terminal after restoring memory (e.g., from a core dump). |
| **`tparm`** / **`tiparm`** | Instantiates parameterized strings (e.g., `cup` for cursor motion). `tiparm` uses variadic args; `tparm` uses fixed args (deprecated). |
| **`tputs`**            | Outputs a string with padding/delays. Uses a `putc`-like function. |
| **`putp`**             | Calls `tputs(str, 1, putchar)` to output to `stdout`. |
| **`vidattr`** / **`vidputs`** | Outputs text with video attributes (e.g., bold). `vidputs` uses a custom `putc` function. |
| **`vid_attr`** / **`vid_puts`** | Wide-character versions of `vidattr`/`vidputs`. Use `WA_`-prefixed attributes. |
| **`mvcur`**            | Low-level cursor movement. Takes old/new coordinates (use `-1` for unknown). |
| **`tigetflag`**        | Returns a Boolean capability (e.g., `xenl`). Returns `-1` (invalid) or `0` (absent). |
| **`tigetnum`**         | Returns a numeric capability (e.g., `cols`). Returns `-2` (invalid) or `-1` (absent). |
| **`tigetstr`**         | Returns a string capability (e.g., `cup`). Returns `(char*)-1` (invalid) or `NULL` (absent). |
| **`tiparm_s`** / **`tiscan_s`** | Safer extensions for parameterized strings. Validate parameter counts/types. |

---

### **Key Variables**

| **Variable**           | **Description** |
|------------------------|----------------|
| **`cur_term`**         | Global pointer to the current `TERMINAL` structure. |
| **`boolnames[]`**, **`boolcodes[]`**, **`boolfnames[]`** | Arrays of Boolean capability names (long/short/termcap). |
| **`numnames[]`**, **`numcodes[]`**, **`numfnames[]`** | Arrays of numeric capability names. |
| **`strnames[]`**, **`strcodes[]`**, **`strfnames[]`** | Arrays of string capability names. |

---

### **Notes**
1. **Initialization**:  
- `setupterm` must be called first. It reads `TERM` and initializes `cur_term`.  
- Checks `LINES`/`COLUMNS` env vars for dimensions unless `use_env(FALSE)` is called.

2. **Output Handling**:  
- Use `tparm`/`tiparm` to format strings (e.g., `tparm(tigetstr("cup"), row, col)`).  
- Send output via `tputs` or `putp` (which handles padding/delays).

3. **Portability**:  
- `setterm` is obsolete (use `setupterm`).  
- `tparm`’s fixed-parameter form is deprecated; prefer `tiparm`.  
- `vid_attr`/`vid_puts` are ncurses extensions.

4. **Legacy**:  
- SVr2/SVr3 compatibility macros (e.g., `fixterm`, `saveterm`) exist but are discouraged.  
- `ttytype` (terminal name) is a legacy global not in X/Open Curses.

---

### **Error Handling**
- `setupterm` returns `ERR` if:  
- Terminal is hardcopy (`errret=1`).  
- Terminal not found/generic (`errret=0`).  
- `terminfo` database missing (`errret=-1`).  
- `tigetflag`/`tigetnum`/`tigetstr` return sentinel values for invalid/absent capabilities.

---

### **Example Workflow**
```c
#include <curses.h>
#include <term.h>

int main() {
int err;
setupterm(NULL, fileno(stdout), &err);  // Initialize terminfo
char *cup = tigetstr("cup");            // Get cursor address string
putp(tparm(cup, 10, 20));               // Move cursor to (10,20)
del_curterm(cur_term);                  // Clean up
return 0;
}
```

For more details, see `terminfo(5)` and `curses(3X)`.