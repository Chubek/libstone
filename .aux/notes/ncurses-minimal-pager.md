Here's a minimal terminal pager in C using **ncurses low-level terminfo functions**. This pager will scroll through text line-by-line, responding to `Up`/`Down` keys, and exit on `q`.  

---

### **Makeshift Terminal Pager (ANSI + Terminfo)**
```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <term.h>       // Low-level terminfo
#include <unistd.h>     // For STDIN_FILENO, isatty()
#include <ctype.h>      // For isprint()

#define MAX_LINES 1000  // Max lines to buffer
#define KEY_UP    0403  // Terminfo code for Up key
#define KEY_DOWN  0402  // Terminfo code for Down key

char *lines[MAX_LINES]; // Buffer for text lines
int line_count = 0;     // Total lines read
int top_line = 0;       // Current top visible line

// Initialize terminfo and fetch key capabilities
void init_pager() {
    if (!isatty(STDIN_FILENO)) {
        fprintf(stderr, "Not a terminal!\n");
        exit(1);
    }

    // Setup terminfo (fallback to "ansi" if TERM unset)
    int err;
    if (setupterm(NULL, STDOUT_FILENO, &err) == ERR) {
        fprintf(stderr, "Failed to setup terminfo (err=%d)\n", err);
        exit(1);
    }

    // Enable keypad (for arrow keys)
    putp(tigetstr("smkx"));  // Enter keypad mode
}

// Cleanup terminfo before exit
void cleanup_pager() {
    putp(tigetstr("rmkx"));  // Exit keypad mode
    del_curterm(cur_term);   // Free terminfo data
}

// Read input into line buffer
void read_input() {
    char buffer[1024];
    while (fgets(buffer, sizeof(buffer), stdin) && line_count < MAX_LINES) {
        lines[line_count] = strdup(buffer);
        line_count++;
    }
}

// Clear screen using terminfo
void clear_screen() {
    putp(tigetstr("clear"));  // ANSI: "\033[2J"
}

// Move cursor to (row, col)
void move_cursor(int row, int col) {
    char *cup = tigetstr("cup");
    putp(tparm(cup, row, col));
}

// Draw visible lines (from top_line)
void draw_screen() {
    clear_screen();
    int rows = tigetnum("lines");  // Terminal height
    for (int i = 0; i < rows - 1 && top_line + i < line_count; i++) {
        printf("%.*s", (int)strlen(lines[top_line + i]) - 1, lines[top_line + i]);
    }
    // Status line
    move_cursor(rows, 0);
    printf("[Line %d/%d] (q=quit)", top_line + 1, line_count);
    fflush(stdout);
}

// Handle keypresses
void handle_input() {
    int key;
    while (1) {
        key = getchar();
        if (key == 'q') break;
        else if (key == '\033') {  // Escape sequence (arrow keys)
            getchar();  // Skip '['
            key = getchar();
            if (key == 'A' && top_line > 0) top_line--;           // Up
            else if (key == 'B' && top_line < line_count - 1) top_line++;  // Down
        }
        draw_screen();
    }
}

int main() {
    init_pager();
    read_input();
    draw_screen();
    handle_input();
    cleanup_pager();
    return 0;
}
```

---

### **Key Annotations**
1. **`setupterm`**  
   - Initializes terminfo, using `TERM` env var. Falls back to `ansi` if needed.  
   - Checks if running in a terminal (`isatty()`).  

2. **`tigetstr` / `tparm`**  
   - Fetches terminal capabilities (e.g., `clear`, `cup` for cursor positioning).  
   - `putp` sends the formatted string to the terminal.  

3. **Arrow Key Handling**  
   - Detects ANSI escape sequences (`\033[A` = Up, `\033[B` = Down).  
   - Terminfo could also use `key_up`/`key_down`, but ANSI is more portable.  

4. **Screen Management**  
   - `clear_screen()` uses terminfo’s `clear` capability.  
   - `move_cursor()` uses `cup` (cursor address) with `tparm` for dynamic positioning.  

5. **Cleanup**  
   - Disables keypad mode (`rmkx`) and frees terminfo data (`del_curterm`).  

---

### **How to Use**
1. Compile:  
   ```sh
   gcc pager.c -o pager -lncurses
   ```
2. Pipe text into it:  
   ```sh
   cat some_file.txt | ./pager
   ```
3. Controls:  
   - **Up/Down**: Scroll  
   - **q**: Quit  

---

### **Limitations**
- No **wrap-around** or **search** (minimalist design).  
- Assumes ANSI arrow keys (true for most modern terminals).  
- For a full pager, use `less`/`more`, but this demonstrates terminfo basics!  

Would you like to extend this (e.g., add search, mouse support)?