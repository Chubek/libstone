# Complete termios Guide for Terminal Pagers

## termios Structure Overview

The `termios` structure controls terminal I/O behavior. It contains several flag fields that control different aspects of terminal operation.

```c
struct termios {
    tcflag_t c_iflag;    /* Input flags */
    tcflag_t c_oflag;    /* Output flags */
    tcflag_t c_cflag;    /* Control flags */
    tcflag_t c_lflag;    /* Local flags */
    cc_t c_cc[NCCS];     /* Control characters */
    speed_t c_ispeed;    /* Input speed (optional) */
    speed_t c_ospeed;    /* Output speed (optional) */
};
```

## Core termios Functions

### Primary Functions

| Function | Purpose | Return Value | Usage in Pagers |
|----------|---------|--------------|-----------------|
| `tcgetattr(fd, termios_p)` | Get terminal attributes | 0 on success, -1 on error | Save original terminal state |
| `tcsetattr(fd, actions, termios_p)` | Set terminal attributes | 0 on success, -1 on error | Apply raw mode settings |
| `tcflush(fd, queue_selector)` | Flush I/O queues | 0 on success, -1 on error | Clear pending input/output |
| `tcdrain(fd)` | Wait for output to complete | 0 on success, -1 on error | Ensure output is sent |
| `tcsendbreak(fd, duration)` | Send break signal | 0 on success, -1 on error | Rarely used in pagers |

### tcsetattr Actions

| Action | Value | Description | When to Use |
|--------|-------|-------------|-------------|
| `TCSANOW` | 0 | Change immediately | Immediate mode changes |
| `TCSADRAIN` | 1 | Change after output drains | Safe mode changes |
| `TCSAFLUSH` | 2 | Change after flushing I/O | Complete reset |

### tcflush Queue Selectors

| Selector | Value | Description | Pager Usage |
|----------|-------|-------------|-------------|
| `TCIFLUSH` | 0 | Flush input queue | Clear typed-ahead keys |
| `TCOFLUSH` | 1 | Flush output queue | Cancel pending output |
| `TCIOFLUSH` | 2 | Flush both queues | Complete I/O reset |

## Input Flags (c_iflag)

Controls input processing and character interpretation.

### Input Processing Flags

| Flag | Hex Value | Description | Effect When Set | Pager Usage |
|------|-----------|-------------|-----------------|-------------|
| `IGNBRK` | 0x00001 | Ignore break condition | Break signals ignored | Usually disabled |
| `BRKINT` | 0x00002 | Break causes interrupt | SIGINT on break | **Disable for raw mode** |
| `IGNPAR` | 0x00004 | Ignore parity errors | Parity errors ignored | Leave default |
| `PARMRK` | 0x00008 | Mark parity errors | Insert error markers | Usually disabled |
| `INPCK` | 0x00010 | Enable input parity check | Check parity on input | **Disable for raw mode** |
| `ISTRIP` | 0x00020 | Strip 8th bit | 7-bit character mode | **Disable for raw mode** |
| `INLCR` | 0x00040 | Map NL to CR | `\n` becomes `\r` | Usually disabled |
| `IGNCR` | 0x00080 | Ignore CR | `\r` characters ignored | Usually disabled |
| `ICRNL` | 0x00100 | Map CR to NL | `\r` becomes `\n` | **Disable for raw mode** |
| `IUCLC` | 0x00200 | Map uppercase to lowercase | Case conversion | Non-standard, avoid |
| `IXON` | 0x00400 | Enable XON/XOFF output control | Ctrl-S/Ctrl-Q flow control | **Disable for raw mode** |
| `IXANY` | 0x00800 | Any char restarts output | Resume on any key | Usually disabled |
| `IXOFF` | 0x01000 | Enable XON/XOFF input control | Send flow control | Usually disabled |
| `IMAXBEL` | 0x02000 | Ring bell on full buffer | Audio feedback | Usually disabled |

### Raw Mode Input Processing

```c
// Disable problematic input processing
termios.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
```

## Output Flags (c_oflag)

Controls output processing and character translation.

### Output Processing Flags

| Flag | Hex Value | Description | Effect When Set | Pager Usage |
|------|-----------|-------------|-----------------|-------------|
| `OPOST` | 0x00001 | Enable output processing | Process output characters | **Disable for raw mode** |
| `OLCUC` | 0x00002 | Map lowercase to uppercase | Case conversion | Non-standard, avoid |
| `ONLCR` | 0x00004 | Map NL to CR-NL | `\n` becomes `\r\n` | Controlled by OPOST |
| `OCRNL` | 0x00008 | Map CR to NL | `\r` becomes `\n` | Usually disabled |
| `ONOCR` | 0x00010 | No CR at column 0 | Skip CR at start | Usually disabled |
| `ONLRET` | 0x00020 | NL performs CR function | `\n` acts like `\r` | Usually disabled |
| `OFILL` | 0x00040 | Use fill characters for delay | Padding with chars | Usually disabled |
| `OFDEL` | 0x00080 | Fill character is DEL | Use DEL vs NUL | Usually disabled |

### Newline Delay Flags

| Flag | Hex Value | Description | Delay Amount |
|------|-----------|-------------|--------------|
| `NLDLY` | 0x00100 | Newline delay mask | Variable |
| `NL0` | 0x00000 | No newline delay | None |
| `NL1` | 0x00100 | Newline delay | ~0.1 seconds |

### Carriage Return Delay Flags

| Flag | Hex Value | Description | Delay Amount |
|------|-----------|-------------|--------------|
| `CRDLY` | 0x00600 | CR delay mask | Variable |
| `CR0` | 0x00000 | No CR delay | None |
| `CR1` | 0x00200 | CR delay depends on column | Variable |
| `CR2` | 0x00400 | CR delay ~0.1 seconds | ~0.1 seconds |
| `CR3` | 0x00600 | CR delay ~0.15 seconds | ~0.15 seconds |

### Tab Delay Flags

| Flag | Hex Value | Description | Behavior |
|------|-----------|-------------|----------|
| `TABDLY` | 0x01800 | Tab delay mask | Variable |
| `TAB0` | 0x00000 | No tab delay | Hardware tabs |
| `TAB1` | 0x00800 | Tab delay | Software tabs |
| `TAB2` | 0x01000 | Tab delay | Software tabs |
| `TAB3` | 0x01800 | Expand tabs to spaces | Software expansion |

### Raw Mode Output Processing

```c
// Disable output processing for raw mode
termios.c_oflag &= ~(OPOST);
```

## Control Flags (c_cflag)

Controls hardware characteristics and communication parameters.

### Character Size Flags

| Flag | Hex Value | Description | Character Size |
|------|-----------|-------------|----------------|
| `CSIZE` | 0x00030 | Character size mask | Variable |
| `CS5` | 0x00000 | 5 bits per character | 5-bit |
| `CS6` | 0x00010 | 6 bits per character | 6-bit |
| `CS7` | 0x00020 | 7 bits per character | 7-bit |
| `CS8` | 0x00030 | 8 bits per character | **8-bit (preferred)** |

### Stop Bits and Parity

| Flag | Hex Value | Description | Effect When Set |
|------|-----------|-------------|-----------------|
| `CSTOPB` | 0x00040 | Two stop bits | Use 2 stop bits |
| `CREAD` | 0x00080 | Enable receiver | **Must be set** |
| `PARENB` | 0x00100 | Enable parity | Parity checking |
| `PARODD` | 0x00200 | Odd parity | Odd vs even parity |
| `HUPCL` | 0x00400 | Hang up on close | Disconnect on close |
| `CLOCAL` | 0x00800 | Ignore modem status | **Set for local terminal** |

### Flow Control

| Flag | Hex Value | Description | Effect When Set |
|------|-----------|-------------|-----------------|
| `CRTSCTS` | 0x80000000 | Hardware flow control | RTS/CTS flow control |

### Raw Mode Control Settings

```c
// Set 8-bit characters, enable receiver, ignore modem
termios.c_cflag |= (CS8 | CREAD | CLOCAL);
termios.c_cflag &= ~(PARENB | CSTOPB | CRTSCTS);
```

## Local Flags (c_lflag)

Controls local terminal behavior and signal generation.

### Signal Generation Flags

| Flag | Hex Value | Description | Signal Generated | Pager Usage |
|------|-----------|-------------|------------------|-------------|
| `ISIG` | 0x00001 | Enable signal chars | SIGINT, SIGQUIT, etc. | **Disable for raw mode** |
| `ICANON` | 0x00002 | Canonical input mode | Line-buffered input | **Disable for raw mode** |
| `XCASE` | 0x00004 | Canonical upper/lower | Case mapping | Obsolete, avoid |
| `ECHO` | 0x00008 | Echo input characters | Characters echoed | **Disable for raw mode** |
| `ECHOE` | 0x00010 | Echo erase char as BS-SP-BS | Visual backspace | Disable for raw mode |
| `ECHOK` | 0x00020 | Echo kill char | Visual line kill | Disable for raw mode |
| `ECHONL` | 0x00040 | Echo newline | `\n` always echoed | Disable for raw mode |
| `ECHOCTL` | 0x00200 | Echo control chars as ^X | Visual control chars | Disable for raw mode |
| `ECHOPRT` | 0x00400 | Print erased chars | Show deletions | Disable for raw mode |
| `ECHOKE` | 0x00800 | Kill line with BS-SP-BS | Visual line erase | Disable for raw mode |
| `FLUSHO` | 0x01000 | Output being flushed | Flush indicator | Usually disabled |
| `NOFLSH` | 0x00080 | No flush on signal | Keep buffers | Usually disabled |
| `TOSTOP` | 0x00100 | Stop background output | SIGTTOU on output | Usually disabled |
| `PENDIN` | 0x20000000 | Retype pending input | Input reprint | Usually disabled |
| `IEXTEN` | 0x08000 | Enable extended functions | Special char processing | **Disable for raw mode** |

### Raw Mode Local Settings

```c
// Disable canonical mode, echo, signals, and extended processing
termios.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
```

## Control Characters (c_cc array)

The `c_cc` array contains special character definitions. Array indices are defined by constants:

### Control Character Indices

| Index | Constant | Default | Description | Pager Usage |
|-------|----------|---------|-------------|-------------|
| 0 | `VINTR` | `^C` (0x03) | Interrupt character | Disable in raw mode |
| 1 | `VQUIT` | `^\` (0x1C) | Quit character | Disable in raw mode |
| 2 | `VERASE` | `^H` (0x08) | Erase character | Not used in raw mode |
| 3 | `VKILL` | `^U` (0x15) | Kill line character | Not used in raw mode |
| 4 | `VEOF` | `^D` (0x04) | End of file | Not used in raw mode |
| 5 | `VTIME` | 0 | Read timeout (deciseconds) | **Set for non-blocking** |
| 6 | `VMIN` | 1 | Minimum chars to read | **Set to 0 for non-blocking** |
| 7 | `VSWTC` | 0 | Switch character | Usually unused |
| 8 | `VSTART` | `^Q` (0x11) | Start character | Flow control |
| 9 | `VSTOP` | `^S` (0x13) | Stop character | Flow control |
| 10 | `VSUSP` | `^Z` (0x1A) | Suspend character | Job control |
| 11 | `VEOL` | 0 | End of line | Additional line delimiter |
| 12 | `VREPRINT` | `^R` (0x12) | Reprint line | Line editing |
| 13 | `VDISCARD` | `^O` (0x0F) | Discard output | Output control |
| 14 | `VWERASE` | `^W` (0x17) | Word erase | Line editing |
| 15 | `VLNEXT` | `^V` (0x16) | Literal next | Escape character |
| 16 | `VEOL2` | 0 | Second EOL character | Additional delimiter |

### Non-Blocking Read Configuration

| Setting | Value | Description | Effect |
|---------|-------|-------------|--------|
| `VMIN = 0, VTIME = 0` | Read returns immediately | Pure non-blocking | Returns 0 if no data |
| `VMIN = 0, VTIME > 0` | Timeout read | Timed read | Waits up to VTIME/10 seconds |
| `VMIN > 0, VTIME = 0` | Blocking read | Wait for VMIN chars | Blocks until enough data |
| `VMIN > 0, VTIME > 0` | Inter-character timeout | Complex timing | Timeout between chars |

### Raw Mode Control Character Setup

```c
// Set up non-blocking read with timeout
termios.c_cc[VMIN] = 0;   // Don't wait for characters
termios.c_cc[VTIME] = 1;  // Wait up to 0.1 seconds
```

## Complete Raw Mode Setup

Here's the complete process for setting up raw mode for a pager:

### Step-by-Step Raw Mode Configuration

```c
struct termios raw_termios, original_termios;

// 1. Save original terminal state
if (tcgetattr(STDIN_FILENO, &original_termios) == -1) {
    perror("tcgetattr");
    exit(1);
}

// 2. Copy to working structure
raw_termios = original_termios;

// 3. Input flags - disable problematic processing
raw_termios.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);

// 4. Output flags - disable output processing
raw_termios.c_oflag &= ~(OPOST);

// 5. Control flags - 8-bit chars, enable receiver
raw_termios.c_cflag |= (CS8);

// 6. Local flags - disable canonical mode, echo, signals
raw_termios.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);

// 7. Control characters - non-blocking read
raw_termios.c_cc[VMIN] = 0;
raw_termios.c_cc[VTIME] = 1;

// 8. Apply settings
if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw_termios) == -1) {
    perror("tcsetattr");
    exit(1);
}
```

## Bitwise Manipulation Patterns

### Common Bitwise Operations

| Operation | Syntax | Purpose | Example |
|-----------|--------|---------|---------|
| Clear bits | `flags &= ~(MASK)` | Turn off specific flags | `c_lflag &= ~(ECHO)` |
| Set bits | `flags |= MASK` | Turn on specific flags | `c_cflag |= CS8` |
| Toggle bits | `flags ^= MASK` | Flip specific flags | `c_lflag ^= ECHO` |
| Test bits | `(flags & MASK) != 0` | Check if flags are set | `if (c_lflag & ICANON)` |
| Clear and set | `flags = (flags & ~MASK) | VALUE` | Replace field value | Character size setting |

### Multi-Flag Operations

```c
// Clear multiple flags at once
termios.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);

// Set multiple flags at once  
termios.c_cflag |= (CS8 | CREAD | CLOCAL);

// Complex field replacement (character size)
termios.c_cflag = (termios.c_cflag & ~CSIZE) | CS8;
```

## Error Handling and Restoration

### Proper Cleanup Pattern

```c
void restore_terminal(void) {
    // Restore original terminal settings
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_termios);
}

void setup_terminal_cleanup(void) {
    // Register cleanup function
    atexit(restore_terminal);
    
    // Handle signals for proper cleanup
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGSEGV, signal_handler);
}

void signal_handler(int sig) {
    restore_terminal();
    exit(1);
}
```

### Validation and Error Checking

| Check | Purpose | Example |
|-------|---------|---------|
| Return value | Function success | `if (tcsetattr(...) == -1)` |
| errno | Specific error | `if (errno == ENOTTY)` |
| isatty() | Terminal detection | `if (!isatty(STDIN_FILENO))` |
| File descriptor | Valid FD | `if (fd < 0)` |

## Advanced termios Usage

### Speed Control

```c
// Set baud rate (if needed)
cfsetispeed(&termios, B9600);   // Input speed
cfsetospeed(&termios, B9600);   // Output speed

// Get current speeds
speed_t ispeed = cfgetispeed(&termios);
speed_t ospeed = cfgetospeed(&termios);
```

### Terminal Capability Detection

```c
bool is_terminal_capable(void) {
    struct termios t;
    
    // Check if stdin is a terminal
    if (!isatty(STDIN_FILENO)) {
        return false;
    }
    
    // Try to get terminal attributes
    if (tcgetattr(STDIN_FILENO, &t) == -1) {
        return false;
    }
    
    return true;
}
```

This comprehensive guide covers all aspects of `termios` manipulation needed for implementing a robust terminal pager with proper raw mode handling and cleanup.
