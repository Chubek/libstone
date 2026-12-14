# ANSI Escape Sequences for Terminal Pagers

## Basic Escape Sequence Structure

All ANSI escape sequences start with the **ESC** character (ASCII 27, `\x1b`, `\033`) followed by additional characters.

### Common Formats

| Format | Description | Example |
|--------|-------------|---------|
| `ESC[` | Control Sequence Introducer (CSI) | `\x1b[` |
| `ESC]` | Operating System Command (OSC) | `\x1b]` |
| `ESC(` | Character Set Selection | `\x1b(` |
| `ESC#` | Double Height/Width | `\x1b#` |

## Cursor Control Sequences

### Cursor Movement

| Sequence | C String | Description | Parameters |
|----------|----------|-------------|------------|
| `ESC[H` | `"\x1b[H"` | Move to home (1,1) | None |
| `ESC[{row};{col}H` | `"\x1b[%d;%dH"` | Move to specific position | row, col (1-based) |
| `ESC[{row};{col}f` | `"\x1b[%d;%df"` | Same as H | row, col (1-based) |
| `ESC[{n}A` | `"\x1b[%dA"` | Move up n lines | n (default 1) |
| `ESC[{n}B` | `"\x1b[%dB"` | Move down n lines | n (default 1) |
| `ESC[{n}C` | `"\x1b[%dC"` | Move right n columns | n (default 1) |
| `ESC[{n}D` | `"\x1b[%dD"` | Move left n columns | n (default 1) |
| `ESC[{n}E` | `"\x1b[%dE"` | Move to beginning of next line | n lines down |
| `ESC[{n}F` | `"\x1b[%dF"` | Move to beginning of prev line | n lines up |
| `ESC[{n}G` | `"\x1b[%dG"` | Move to column n | column (1-based) |

### Cursor Visibility

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[?25l` | `"\x1b[?25l"` | Hide cursor |
| `ESC[?25h` | `"\x1b[?25h"` | Show cursor |
| `ESC[?12l` | `"\x1b[?12l"` | Stop cursor blinking |
| `ESC[?12h` | `"\x1b[?12h"` | Start cursor blinking |

### Cursor Position Save/Restore

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[s` | `"\x1b[s"` | Save cursor position |
| `ESC[u` | `"\x1b[u"` | Restore cursor position |
| `ESC7` | `"\x1b7"` | Save cursor & attributes |
| `ESC8` | `"\x1b8"` | Restore cursor & attributes |

## Screen Clearing and Scrolling

### Screen Clearing

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[2J` | `"\x1b[2J"` | Clear entire screen |
| `ESC[0J` | `"\x1b[0J"` | Clear from cursor to end |
| `ESC[1J` | `"\x1b[1J"` | Clear from start to cursor |
| `ESC[3J` | `"\x1b[3J"` | Clear screen and scrollback |

### Line Clearing

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[K` | `"\x1b[K"` | Clear from cursor to end of line |
| `ESC[0K` | `"\x1b[0K"` | Clear from cursor to end of line |
| `ESC[1K` | `"\x1b[1K"` | Clear from start of line to cursor |
| `ESC[2K` | `"\x1b[2K"` | Clear entire line |

### Scrolling

| Sequence | C String | Description | Parameters |
|----------|----------|-------------|------------|
| `ESC[{n}S` | `"\x1b[%dS"` | Scroll up n lines | n (default 1) |
| `ESC[{n}T` | `"\x1b[%dT"` | Scroll down n lines | n (default 1) |
| `ESC[{top};{bottom}r` | `"\x1b[%d;%dr"` | Set scroll region | top, bottom rows |

## Text Formatting and Colors

### Basic Text Attributes

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[0m` | `"\x1b[0m"` | Reset all attributes |
| `ESC[1m` | `"\x1b[1m"` | Bold/Bright |
| `ESC[2m` | `"\x1b[2m"` | Dim |
| `ESC[3m` | `"\x1b[3m"` | Italic |
| `ESC[4m` | `"\x1b[4m"` | Underline |
| `ESC[5m` | `"\x1b[5m"` | Slow blink |
| `ESC[6m` | `"\x1b[6m"` | Fast blink |
| `ESC[7m` | `"\x1b[7m"` | Reverse video |
| `ESC[8m` | `"\x1b[8m"` | Conceal |
| `ESC[9m` | `"\x1b[9m"` | Strikethrough |

### Reset Specific Attributes

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[21m` | `"\x1b[21m"` | Reset bold |
| `ESC[22m` | `"\x1b[22m"` | Reset dim |
| `ESC[23m` | `"\x1b[23m"` | Reset italic |
| `ESC[24m` | `"\x1b[24m"` | Reset underline |
| `ESC[25m` | `"\x1b[25m"` | Reset blink |
| `ESC[27m` | `"\x1b[27m"` | Reset reverse |
| `ESC[28m` | `"\x1b[28m"` | Reset conceal |
| `ESC[29m` | `"\x1b[29m"` | Reset strikethrough |

### Standard Colors (3/4-bit)

#### Foreground Colors

| Sequence | C String | Color |
|----------|----------|-------|
| `ESC[30m` | `"\x1b[30m"` | Black |
| `ESC[31m` | `"\x1b[31m"` | Red |
| `ESC[32m` | `"\x1b[32m"` | Green |
| `ESC[33m` | `"\x1b[33m"` | Yellow |
| `ESC[34m` | `"\x1b[34m"` | Blue |
| `ESC[35m` | `"\x1b[35m"` | Magenta |
| `ESC[36m` | `"\x1b[36m"` | Cyan |
| `ESC[37m` | `"\x1b[37m"` | White |
| `ESC[39m` | `"\x1b[39m"` | Default |

#### Bright Foreground Colors

| Sequence | C String | Color |
|----------|----------|-------|
| `ESC[90m` | `"\x1b[90m"` | Bright Black (Gray) |
| `ESC[91m` | `"\x1b[91m"` | Bright Red |
| `ESC[92m` | `"\x1b[92m"` | Bright Green |
| `ESC[93m` | `"\x1b[93m"` | Bright Yellow |
| `ESC[94m` | `"\x1b[94m"` | Bright Blue |
| `ESC[95m` | `"\x1b[95m"` | Bright Magenta |
| `ESC[96m` | `"\x1b[96m"` | Bright Cyan |
| `ESC[97m` | `"\x1b[97m"` | Bright White |

#### Background Colors

| Sequence | C String | Color |
|----------|----------|-------|
| `ESC[40m` | `"\x1b[40m"` | Black background |
| `ESC[41m` | `"\x1b[41m"` | Red background |
| `ESC[42m` | `"\x1b[42m"` | Green background |
| `ESC[43m` | `"\x1b[43m"` | Yellow background |
| `ESC[44m` | `"\x1b[44m"` | Blue background |
| `ESC[45m` | `"\x1b[45m"` | Magenta background |
| `ESC[46m` | `"\x1b[46m"` | Cyan background |
| `ESC[47m` | `"\x1b[47m"` | White background |
| `ESC[49m` | `"\x1b[49m"` | Default background |

#### Bright Background Colors

| Sequence | C String | Color |
|----------|----------|-------|
| `ESC[100m` | `"\x1b[100m"` | Bright Black background |
| `ESC[101m` | `"\x1b[101m"` | Bright Red background |
| `ESC[102m` | `"\x1b[102m"` | Bright Green background |
| `ESC[103m` | `"\x1b[103m"` | Bright Yellow background |
| `ESC[104m` | `"\x1b[104m"` | Bright Blue background |
| `ESC[105m` | `"\x1b[105m"` | Bright Magenta background |
| `ESC[106m` | `"\x1b[106m"` | Bright Cyan background |
| `ESC[107m` | `"\x1b[107m"` | Bright White background |

### Extended Colors (8-bit)

| Sequence | C String | Description | Range |
|----------|----------|-------------|-------|
| `ESC[38;5;{n}m` | `"\x1b[38;5;%dm"` | Set foreground color | 0-255 |
| `ESC[48;5;{n}m` | `"\x1b[48;5;%dm"` | Set background color | 0-255 |

#### 8-bit Color Ranges

| Range | Description |
|-------|-------------|
| 0-15 | Standard colors (same as 3/4-bit) |
| 16-231 | 216 colors (6×6×6 RGB cube) |
| 232-255 | 24 grayscale colors |

### True Color (24-bit RGB)

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[38;2;{r};{g};{b}m` | `"\x1b[38;2;%d;%d;%dm"` | Set RGB foreground |
| `ESC[48;2;{r};{g};{b}m` | `"\x1b[48;2;%d;%d;%dm"` | Set RGB background |

## Terminal Mode Control

### Screen Buffer

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[?47h` | `"\x1b[?47h"` | Use alternate screen buffer |
| `ESC[?47l` | `"\x1b[?47l"` | Use normal screen buffer |
| `ESC[?1049h` | `"\x1b[?1049h"` | Enable alternate screen + save cursor |
| `ESC[?1049l` | `"\x1b[?1049l"` | Disable alternate screen + restore cursor |

### Mouse Support

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[?1000h` | `"\x1b[?1000h"` | Enable basic mouse reporting |
| `ESC[?1000l` | `"\x1b[?1000l"` | Disable basic mouse reporting |
| `ESC[?1002h` | `"\x1b[?1002h"` | Enable button event tracking |
| `ESC[?1002l` | `"\x1b[?1002l"` | Disable button event tracking |
| `ESC[?1003h` | `"\x1b[?1003h"` | Enable all event tracking |
| `ESC[?1003l` | `"\x1b[?1003l"` | Disable all event tracking |
| `ESC[?1006h` | `"\x1b[?1006h"` | Enable SGR mouse mode |
| `ESC[?1006l` | `"\x1b[?1006l"` | Disable SGR mouse mode |

### Application Mode

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[?1h` | `"\x1b[?1h"` | Enable application cursor keys |
| `ESC[?1l` | `"\x1b[?1l"` | Disable application cursor keys |

## Querying Terminal

### Device Status Report

| Sequence | C String | Description | Response |
|----------|----------|-------------|----------|
| `ESC[6n` | `"\x1b[6n"` | Query cursor position | `ESC[{row};{col}R` |
| `ESC[0c` | `"\x1b[0c"` | Query device attributes | Various |
| `ESC[>c` | `"\x1b[>c"` | Query secondary attributes | Various |

### Terminal Size Query

| Sequence | C String | Description |
|----------|----------|-------------|
| `ESC[18t` | `"\x1b[18t"` | Report terminal size in characters |
| `ESC[19t` | `"\x1b[19t"` | Report screen size in characters |

## Implementation in C

### Basic Output Function

```c
#include <unistd.h>
#include <stdio.h>

// Simple escape sequence output
void write_escape(const char *seq) {
    write(STDOUT_FILENO, seq, strlen(seq));
}

// Formatted escape sequence output
void write_escape_fmt(const char *fmt, ...) {
    char buffer[256];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    write(STDOUT_FILENO, buffer, len);
}
```

### Common Pager Functions

```c
// Clear screen and move to home
void clear_screen(void) {
    write_escape("\x1b[2J\x1b[H");
}

// Move cursor to specific position
void move_cursor(int row, int col) {
    write_escape_fmt("\x1b[%d;%dH", row, col);
}

// Set colors
void set_color(int fg, int bg) {
    if (fg >= 0) write_escape_fmt("\x1b[38;5;%dm", fg);
    if (bg >= 0) write_escape_fmt("\x1b[48;5;%dm", bg);
}

// Reset all formatting
void reset_format(void) {
    write_escape("\x1b[0m");
}

// Hide/show cursor
void hide_cursor(void) {
    write_escape("\x1b[?25l");
}

void show_cursor(void) {
    write_escape("\x1b[?25h");
}

// Enter/exit alternate screen
void enter_alt_screen(void) {
    write_escape("\x1b[?1049h");
}

void exit_alt_screen(void) {
    write_escape("\x1b[?1049l");
}
```

### Buffered Output for Performance

```c
#define BUFFER_SIZE 4096

typedef struct {
    char buffer[BUFFER_SIZE];
    int pos;
} output_buffer_t;

static output_buffer_t out_buf = {0};

void buf_write(const char *data, int len) {
    if (out_buf.pos + len >= BUFFER_SIZE) {
        buf_flush();
    }
    memcpy(out_buf.buffer + out_buf.pos, data, len);
    out_buf.pos += len;
}

void buf_write_escape(const char *seq) {
    buf_write(seq, strlen(seq));
}

void buf_flush(void) {
    if (out_buf.pos > 0) {
        write(STDOUT_FILENO, out_buf.buffer, out_buf.pos);
        out_buf.pos = 0;
    }
}
```

## Practical Pager Usage Examples

### Basic Screen Setup

```c
void pager_init(void) {
    // Save terminal state, enter raw mode (not shown)
    
    // Enter alternate screen buffer
    buf_write_escape("\x1b[?1049h");
    
    // Hide cursor during rendering
    buf_write_escape("\x1b[?25l");
    
    // Clear screen
    buf_write_escape("\x1b[2J\x1b[H");
    
    buf_flush();
}

void pager_cleanup(void) {
    // Show cursor
    buf_write_escape("\x1b[?25h");
    
    // Exit alternate screen buffer
    buf_write_escape("\x1b[?1049l");
    
    buf_flush();
    
    // Restore terminal state (not shown)
}
```

### Status Line with Colors

```c
void draw_status_line(const char *filename, int line_num, int total_lines) {
    // Move to bottom of screen
    move_cursor(terminal_height, 1);
    
    // Set reverse video for status line
    buf_write_escape("\x1b[7m");
    
    // Clear the line
    buf_write_escape("\x1b[K");
    
    // Write status information
    char status[256];
    snprintf(status, sizeof(status), " %s - Line %d of %d ", 
             filename, line_num, total_lines);
    buf_write(status, strlen(status));
    
    // Reset formatting
    buf_write_escape("\x1b[0m");
}
```

### Syntax Highlighting Example

```c
void highlight_line(const char *line, int syntax_type) {
    const char *ptr = line;
    
    while (*ptr) {
        if (is_keyword(ptr)) {
            buf_write_escape("\x1b[1;34m");  // Bold blue
            ptr += write_keyword(ptr);
            buf_write_escape("\x1b[0m");     // Reset
        } else if (*ptr == '"') {
            buf_write_escape("\x1b[32m");    // Green
            ptr += write_string(ptr);
            buf_write_escape("\x1b[0m");     // Reset
        } else {
            buf_write(ptr, 1);
            ptr++;
        }
    }
}
```

### Search Highlighting

```c
void highlight_search_matches(const char *line, const char *pattern) {
    const char *match = strstr(line, pattern);
    const char *ptr = line;
    
    while (match) {
        // Write text before match
        buf_write(ptr, match - ptr);
        
        // Highlight match
        buf_write_escape("\x1b[43;30m");  // Yellow background, black text
        buf_write(match, strlen(pattern));
        buf_write_escape("\x1b[0m");      // Reset
        
        ptr = match + strlen(pattern);
        match = strstr(ptr, pattern);
    }
    
    // Write remaining text
    buf_write(ptr, strlen(ptr));
}
```

## Terminal Capability Detection

Some terminals don't support all escape sequences. Here's how to detect capabilities:

```c
bool supports_colors(void) {
    const char *term = getenv("TERM");
    if (!term) return false;
    
    // Basic color support detection
    return (strstr(term, "color") != NULL ||
            strstr(term, "xterm") != NULL ||
            strstr(term, "screen") != NULL);
}

bool supports_true_color(void) {
    const char *colorterm = getenv("COLORTERM");
    return (colorterm && 
            (strcmp(colorterm, "truecolor") == 0 || 
             strcmp(colorterm, "24bit") == 0));
}
```

This comprehensive reference covers the essential ANSI escape sequences needed for implementing a terminal pager, along with practical C code examples for sending them to the terminal efficiently.
