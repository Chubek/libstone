### **Comprehensive Signal Handling in POSIX Shells**

Signal handling is fundamental to proper shell operation, especially regarding job control, foreground/background processes, and terminal management. Here's a detailed breakdown:

---

#### **1. Key Signals and Default Behaviors**
| Signal  | Value | Origin       | Default Action       | Shell Handling                                   |
|---------|-------|--------------|----------------------|-------------------------------------------------|
| SIGINT  | 2     | Keyboard     | Terminate process    | Terminate foreground job (Ctrl-C)               |
| SIGQUIT | 3     | Keyboard     | Terminate + core     | Terminate foreground job (Ctrl-\)               |
| SIGTSTP | 18    | Keyboard     | Stop process         | Suspend foreground job (Ctrl-Z)                 |
| SIGCONT | 19    | Terminal     | Continue if stopped  | Resume stopped job (`fg`/`bg`)                 |
| SIGCHLD | 17    | Kernel       | Ignore               | Reap terminated/stopped children                |
| SIGTTIN | 21    | Kernel       | Stop process         | Background job tries to read terminal           |
| SIGTTOU | 22    | Kernel       | Stop process         | Background job tries to write terminal          |

---

#### **2. Interactive vs. Non-Interactive Shells**
| Feature               | Interactive Shell                 | Non-Interactive Shell           |
|-----------------------|-----------------------------------|---------------------------------|
| **Job Control**       | Enabled                           | Disabled                        |
| **Signals**           | Handle SIGINT/SIGTSTP/SIGQUIT     | Ignore most signals             |
| **Terminal Control**  | Manages foreground process group  | No terminal ownership           |
| **Background Jobs**   | Supported (`&`, `jobs`, `bg`)     | Not supported                   |
| **Prompt**            | Displayed                         | Not displayed                   |

---

#### **3. Foreground Job Signal Handling**
**Lifecycle:**
```mermaid
sequenceDiagram
    User->>Shell: Presses Ctrl-C (SIGINT)
    Shell->>Foreground Job: Send SIGINT to entire process group
    Kernel->>Job: Terminates all processes
    Kernel->>Shell: Sends SIGCHLD
    Shell->>Shell: Reaps processes, updates job state
    Shell->>Terminal: Restores control (tcsetpgrp())
```

**Key Actions:**
1. **SIGINT/SIGQUIT**: Sent to entire foreground process group
2. **SIGTSTP**: 
   - Suspends entire process group
   - Shell moves job to `JOB_STOPPED` state
   - Prints `[1]+ Stopped [command]`
3. **Terminal Control**: 
   ```c
   void give_terminal_to(Job *job) {
       tcsetpgrp(shell_terminal, job->pgid);
       // Set job's terminal modes if job was stopped
}
```

---

#### **4. Background Job Signal Handling**
**Restrictions:**
- **SIGINT/SIGQUIT**: Ignored by default (unless `trap`ed)
- **SIGTTIN/SIGTTOU**: Automatically stop job if it tries terminal I/O
- **No Terminal Access**: Background jobs get `EPIPE`/`EIO` on terminal access

**Job State Transitions:**
```mermaid
stateDiagram-v2
[*] --> Background: '&'
Background --> Stopped: SIGTTIN/SIGTTOU/SIGTSTP
Stopped --> Background: bg command
Stopped --> Foreground: fg command
Background --> Terminated: Normal exit
```

**Example: Background job reading terminal**
```c
void handle_sigttin(Job *job) {
job->state = JOB_STOPPED;
printf("\n[%d] Stopped (tty input) %s\n", job->id, job->command);
}
```

---

#### **5. Signal Handler Implementation**
**Core Handlers:**
```c
// SIGCHLD: Reap terminated/stopped children
void sigchld_handler(int sig) {
int status;
pid_t pid;

while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED)) > 0) {
Job *job = find_job_by_pid(pid);
if (!job) continue;

if (WIFEXITED(status)) {
remove_process(job, pid);
if (job_processes_empty(job)) {
job->state = JOB_TERMINATED;
}
}
else if (WIFSIGNALED(status)) {
printf("\n[%d] Terminated by signal %d\n", job->id, WTERMSIG(status));
job->state = JOB_TERMINATED;
}
else if (WIFSTOPPED(status)) {
job->state = JOB_STOPPED;
printf("\n[%d] Stopped by signal %d\n", job->id, WSTOPSIG(status));
}
}
}

// SIGINT: Terminate foreground job
void sigint_handler(int sig) {
if (foreground_job) {
kill(-foreground_job->pgid, SIGINT);
}
}

// SIGTSTP: Suspend foreground job
void sigtstp_handler(int sig) {
if (foreground_job) {
kill(-foreground_job->pgid, SIGTSTP);
}
}

// SIGCONT: Resume job (called by fg/bg)
void continue_job(Job *job, bool foreground) {
kill(-job->pgid, SIGCONT);
job->state = foreground ? JOB_FOREGROUND : JOB_BACKGROUND;
if (foreground) give_terminal_to(job->pgid);
}
```

---

#### **6. Terminal Management**
**Critical System Calls:**
```c
// Shell initialization
void init_shell() {
shell_terminal = STDIN_FILENO;
shell_pgid = getpgrp();

// Become process group leader if interactive
if (isatty(shell_terminal)) {
setpgid(0, 0);
tcsetpgrp(shell_terminal, shell_pgid);
tcgetattr(shell_terminal, &shell_tmodes);
}
}

// Foreground job setup
void launch_foreground_job(Job *job) {
setpgid(job->pgid);  // Create new process group
tcsetpgrp(shell_terminal, job->pgid);

// Set terminal modes to "raw" for job
struct termios job_tmodes = shell_tmodes;
cfmakeraw(&job_tmodes);
tcsetattr(shell_terminal, TCSADRAIN, &job_tmodes);
}
```

---

#### **7. Special Cases**
**1. Orphaned Process Groups:**
- Parent shell terminates while children still running
- Children get `SIGHUP` + `SIGCONT` (POSIX requirement)
- Prevent with `disown` or `nohup`

**2. Stopped Jobs at Shell Exit:**
```c
void shell_exit() {
Job *j = jobs;
while (j) {
if (j->state == JOB_STOPPED) {
kill(-j->pgid, SIGHUP);  // Send HUP to stopped children
kill(-j->pgid, SIGCONT); // Ensure they terminate
}
j = j->next;
}
}
```

**3. Signal Propagation in Pipelines:**
- `kill(-pgid, sig)` sends signal to entire process group
- Critical for proper pipeline termination:
```sh
sleep 100 | grep "foo"  # Ctrl-C kills both processes
```

---

#### **8. Non-Interactive Shell Differences**
- **No Job Control**: All commands run in foreground
- **No Signal Handling**: Default dispositions remain (except ignored SIGINT/SIGQUIT)
- **SIGCHLD Handling**: Still required to reap children
- **Example**: Shell scripts ignore `SIGTSTP`/`SIGTTIN`

---

### **Summary: Signal Handling Workflow**
```mermaid
graph TD
A[User/System Event] --> B{Interactive?}
B -->|Yes| C[Handle via Shell Signal Handlers]
B -->|No| D[Ignore/Default Handling]
C --> E{Foreground Job?}
E -->|Yes| F[Send Signal to Process Group]
E -->|No| G[Handle Background Restrictions]
F --> H[SIGCHLD to Reap Processes]
G --> I[Stop Job on SIGTTIN/SIGTTOU]
H --> J[Update Job State]
J --> K[Notify User if Interactive]
```

### **Key Takeaways**
1. **Foreground Jobs**: Receive terminal signals (`SIGINT`, `SIGTSTP`)
2. **Background Jobs**: 
- Ignore `SIGINT`/`SIGQUIT` 
- Stop on terminal I/O (`SIGTTIN`/`SIGTTOU`)
3. **SIGCHLD**: Critical for tracking job state changes
4. **Terminal Control**: 
- `tcsetpgrp()` switches control between shell/jobs
- Terminal modes reset after foreground jobs
5. **Orphan Handling**: Special rules for process group termination

This architecture ensures POSIX-compliant job control with proper signal propagation, terminal management, and user feedback while maintaining process isolation.