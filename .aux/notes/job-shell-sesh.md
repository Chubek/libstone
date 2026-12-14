# Process Groups, Sessions, and Terminal Control in POSIX Shells

## Overview

POSIX shells must manage complex relationships between processes, process groups, sessions, and terminal control to implement job control correctly. This involves coordinating multiple system calls and understanding their interactions.

## Core Concepts

### Process Hierarchy

| Level | Description | Example |
|-------|-------------|---------|
| **Process** | Individual running program | `bash`, `ls`, `grep` |
| **Process Group** | Collection of related processes | Pipeline: `ls \| grep foo` |
| **Session** | Collection of process groups | All processes started from one terminal login |

### Identifiers

| Type | Identifier | Purpose |
|------|------------|---------|
| Process ID | `pid_t pid` | Unique process identifier |
| Process Group ID | `pid_t pgid` | Identifies process group |
| Session ID | `pid_t sid` | Identifies session |
| Process Group Leader | `pid == pgid` | First process in group |
| Session Leader | `pid == sid` | First process in session |

## Process Group Functions

### `getpgid()` vs `getpgrp()`

| Function | Signature | Purpose | Flexibility |
|----------|-----------|---------|-------------|
| `getpgid(pid_t pid)` | `pid_t getpgid(pid_t pid)` | Get PGID of specified process | Can query any process |
| `getpgrp(void)` | `pid_t getpgrp(void)` | Get PGID of calling process | Only current process |

```c
// Examples
pid_t my_pgid = getpgrp();           // Get my process group
pid_t child_pgid = getpgid(child_pid); // Get child's process group
```

### `setpgid()` vs `setpgrp()`

| Function | Signature | Purpose | Flexibility |
|----------|-----------|---------|-------------|
| `setpgid(pid_t pid, pid_t pgid)` | `int setpgid(pid_t pid, pid_t pgid)` | Set PGID of specified process | Can modify any process |
| `setpgrp(void)` | `int setpgrp(void)` | Set calling process as group leader | Only current process |

```c
// Examples
setpgid(0, 0);        // Make current process a group leader
setpgid(child, child); // Make child a group leader
setpgrp();            // Equivalent to setpgid(0, 0)
```

### Key Differences

| Aspect | `getpgid/setpgid` | `getpgrp/setpgrp` |
|--------|-------------------|-------------------|
| **Target Process** | Any process (via PID) | Only calling process |
| **Flexibility** | High - can specify both PID and PGID | Low - fixed behavior |
| **Use Case** | General process group management | Simple group leader creation |
| **POSIX Status** | Standard | Legacy (but still supported) |

## Session Functions

### Session Management

| Function | Signature | Purpose |
|----------|-----------|---------|
| `getsid(pid_t pid)` | `pid_t getsid(pid_t pid)` | Get session ID of process |
| `setsid(void)` | `pid_t setsid(void)` | Create new session |

### `setsid()` Rules and Effects

| Condition | Requirement | Result if Successful |
|-----------|-------------|---------------------|
| **Caller Status** | Must NOT be process group leader | Becomes session leader |
| **New Session** | Creates new session | `pid == sid` |
| **New Process Group** | Creates new process group | `pid == pgid` |
| **Terminal** | Loses controlling terminal | No controlling terminal |

```c
if (setsid() == -1) {
    // Failed - probably already a process group leader
    perror("setsid");
}
```

## Terminal Control Functions

### Foreground Process Group Control

| Function | Signature | Purpose |
|----------|-----------|---------|
| `tcgetpgrp(int fd)` | `pid_t tcgetpgrp(int fd)` | Get foreground process group |
| `tcsetpgrp(int fd, pid_t pgrp)` | `int tcsetpgrp(int fd, pid_t pgrp)` | Set foreground process group |

### Terminal Access Rules

| Process Group Status | Terminal Access | Signal Behavior |
|---------------------|-----------------|-----------------|
| **Foreground** | Can read/write freely | Receives keyboard signals |
| **Background** | Read triggers SIGTTIN | Write may trigger SIGTTOU |
| **Orphaned** | Cannot access terminal | SIGHUP/SIGCONT on orphaning |

## Shell Implementation Patterns

### Shell Initialization Sequence

| Step | Action | System Call | Purpose |
|------|--------|-------------|---------|
| 1 | Check if interactive | `isatty(STDIN_FILENO)` | Determine if job control needed |
| 2 | Get current PGID | `getpgrp()` | Check current group status |
| 3 | Wait for foreground | Loop with `tcgetpgrp()` | Ensure shell is in foreground |
| 4 | Ignore job control signals | `signal()` calls | Prevent shell from being stopped |
| 5 | Create shell process group | `setpgid(getpid(), getpid())` | Put shell in own group |
| 6 | Take terminal control | `tcsetpgrp(STDIN_FILENO, getpid())` | Make shell foreground |
| 7 | Save terminal state | `tcgetattr()` | Preserve terminal settings |

```c
void init_shell(void) {
    shell_terminal = STDIN_FILENO;
    shell_interactive = isatty(shell_terminal);
    
    if (shell_interactive) {
        // Step 3: Wait until we're in foreground
        while (tcgetpgrp(shell_terminal) != (shell_pgid = getpgrp())) {
            kill(-shell_pgid, SIGTTIN);
        }
        
        // Step 4: Ignore job control signals
        signal(SIGINT, SIG_IGN);
        signal(SIGQUIT, SIG_IGN);
        signal(SIGTSTP, SIG_IGN);
        signal(SIGTTIN, SIG_IGN);
        signal(SIGTTOU, SIG_IGN);
        
        // Step 5: Create shell process group
        shell_pgid = getpid();
        if (setpgid(shell_pgid, shell_pgid) < 0) {
            perror("setpgid");
            exit(1);
        }
        
        // Step 6: Take control of terminal
        tcsetpgrp(shell_terminal, shell_pgid);
        
        // Step 7: Save terminal state
        tcgetattr(shell_terminal, &shell_tmodes);
    }
}
```

### Job Execution Patterns

#### Foreground Job Execution

| Phase | Shell Action | Child Action | Terminal Control |
|-------|--------------|--------------|------------------|
| **Fork** | `fork()` creates child | - | Shell has terminal |
| **Setup** | `setpgid(child, child)` | `setpgid(0, 0)` | Shell has terminal |
| **Transfer** | `tcsetpgrp(fd, child_pgid)` | - | Child gets terminal |
| **Wait** | `waitpid()` with WUNTRACED | `exec()` new program | Child has terminal |
| **Reclaim** | `tcsetpgrp(fd, shell_pgid)` | - | Shell reclaims terminal |

#### Background Job Execution

| Phase | Shell Action | Child Action | Terminal Control |
|-------|--------------|--------------|------------------|
| **Fork** | `fork()` creates child | - | Shell keeps terminal |
| **Setup** | `setpgid(child, child)` | `setpgid(0, 0)` | Shell keeps terminal |
| **Continue** | No `tcsetpgrp()` call | `exec()` new program | Shell keeps terminal |
| **Track** | Add to job list | - | Shell keeps terminal |

### Signal Handling in Job Control

| Signal | When Sent | Shell Response | Job Response |
|--------|-----------|----------------|--------------|
| **SIGCHLD** | Child exits/stops | Update job status, reap zombie | N/A |
| **SIGINT** | Ctrl+C pressed | Ignore (if interactive) | Terminate (if foreground) |
| **SIGTSTP** | Ctrl+Z pressed | Ignore | Stop (if foreground) |
| **SIGTTIN** | Background read from terminal | Stop background job | Stop |
| **SIGTTOU** | Background write to terminal | Stop background job | Stop |

## Common Patterns and Examples

### Pipeline Process Group Creation

```c
// For: cmd1 | cmd2 | cmd3
pid_t pgid = 0;  // Will be set to first process PID

for (int i = 0; i < num_commands; i++) {
    pid_t pid = fork();
    if (pid == 0) {
        // Child process
        if (pgid == 0) pgid = getpid();  // First process becomes leader
        setpgid(0, pgid);                // Join the pipeline group
        
        // Set up pipes, exec command...
    } else {
        // Parent (shell)
        if (pgid == 0) pgid = pid;       // Remember first process PID
        setpgid(pid, pgid);              // Put child in pipeline group
    }
}
```

### Job State Transitions

| Current State | Event | New State | Actions |
|---------------|-------|-----------|---------|
| **RUNNING (FG)** | SIGTSTP | STOPPED | Move to background, shell reclaims terminal |
| **RUNNING (BG)** | Exit | DONE | Remove from job list |
| **STOPPED** | `fg` command | RUNNING (FG) | Send SIGCONT, give terminal |
| **STOPPED** | `bg` command | RUNNING (BG) | Send SIGCONT, keep in background |

### Error Handling Patterns

| Scenario | Check | Error Handling |
|----------|-------|----------------|
| **Terminal not available** | `isatty()` returns 0 | Disable job control |
| **Can't create process group** | `setpgid()` returns -1 | Exit with error |
| **Can't control terminal** | `tcsetpgrp()` returns -1 | Continue without job control |
| **Process group leader calls `setsid()`** | `setsid()` returns -1 | Fork first, then `setsid()` |

## Advanced Concepts

### Session Leadership and Controlling Terminals

| Session Leader Status | Terminal Relationship | Implications |
|----------------------|----------------------|--------------|
| **Has controlling terminal** | Can receive SIGHUP on disconnect | Responsible for cleanup |
| **No controlling terminal** | Immune to terminal disconnect | Daemon-like behavior |

### Process Group Orphaning

| Condition | Definition | Consequence |
|-----------|------------|-------------|
| **Orphaned Process Group** | No parent in same session | Cannot be continued |
| **Stopped Orphan** | Orphaned group with stopped processes | Receives SIGHUP then SIGCONT |

### Race Conditions and Solutions

| Race Condition | Problem | Solution |
|----------------|---------|----------|
| **Parent vs Child `setpgid()`** | Both try to set child's PGID | Both call it - one will succeed |
| **Terminal handoff** | Child execs before getting terminal | Use `tcsetpgrp()` after `setpgid()` |
| **Signal delivery** | SIGCHLD arrives before job setup | Block SIGCHLD during job creation |

## Implementation Checklist

### Shell Initialization
- [ ] Check if running interactively with `isatty()`
- [ ] Wait for foreground control with `tcgetpgrp()` loop
- [ ] Ignore job control signals
- [ ] Create shell process group with `setpgid()`
- [ ] Take terminal control with `tcsetpgrp()`
- [ ] Save terminal attributes with `tcgetattr()`

### Job Execution
- [ ] Fork child process
- [ ] Set up process groups in both parent and child
- [ ] Handle terminal control transfer for foreground jobs
- [ ] Set up signal handlers appropriately
- [ ] Track jobs in data structures
- [ ] Handle job state transitions

### Signal Management
- [ ] Install SIGCHLD handler for job status updates
- [ ] Ignore interactive signals in shell
- [ ] Restore default signal handlers in child processes
- [ ] Handle terminal access signals (SIGTTIN/SIGTTOU)

This comprehensive system enables proper job control, allowing users to start, stop, and manage multiple processes while maintaining terminal control and proper signal handling.
