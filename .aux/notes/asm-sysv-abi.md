The **System V Application Binary Interface (ABI) for x86-64**, often informally called the **SysV AMD64 ABI** (due to AMD's initial development of the x86-64 architecture), is a set of specifications that defines how programs interact at a binary level on Unix-like operating systems (like Linux, macOS, and BSD). It's crucial for ensuring that code compiled by different compilers or written in different languages can interoperate.

---

### What is an ABI? 📚

An **Application Binary Interface (ABI)** is like a contract between compiled programs and the operating system or other compiled code. It specifies low-level details that aren't typically visible in source code, such as:

* **Calling Conventions:** How functions pass arguments and return values.
* **Register Usage:** Which registers a function can freely use and which it must preserve.
* **Stack Layout:** How the stack is organized for function calls and local variables.
* **Data Type Representation:** The size, alignment, and memory layout of basic data types (e.g., `int`, `float`, pointers).
* **Object File Formats:** The structure of `.o` files and executable binaries (e.g., ELF).
* **System Call Interface:** How user-space programs interact with the kernel.

Without a standardized ABI, different parts of a program (e.g., a library compiled with GCC and an application compiled with Clang) might not be able to link or run together correctly.

---

### Key Aspects of the SysV AMD64 ABI 🛠️

#### 1. Calling Convention (Function Arguments)

This is one of the most visible parts of the ABI when writing assembly.

* **Integer and Pointer Arguments:** The first six integer or pointer arguments are passed in specific general-purpose registers, in order:
    1.  `%rdi`
    2.  `%rsi`
    3.  `%rdx`
    4.  `%rcx`
    5.  `%r8`
    6.  `%r9`
* **Floating-Point Arguments:** The first eight floating-point (single or double precision) or vector arguments are passed in the XMM registers:
    1.  `%xmm0`
    2.  `%xmm1`
    3.  `%xmm2`
    4.  `%xmm3`
    5.  `%xmm4`
    6.  `%xmm5`
    7.  `%xmm6`
    8.  `%xmm7`
    These are used regardless of how many integer arguments precede them.
* **Additional Arguments:** Any arguments beyond the first six integer/pointer or eight floating-point/vector registers are **passed on the stack**, pushed in **right-to-left order** (meaning the last argument is pushed first, so it ends up at the highest address on the stack).
* **Return Values:**
    * **Integer/Pointer:** Return values up to $64$ bits are typically returned in `%rax`. For $128$-bit values, the higher $64$ bits go in `%rdx`.
    * **Floating-Point:** Floating-point return values are returned in `%xmm0`.
    * **Large Structures/Objects:** If a function returns a large structure or object (typically larger than $16$ bytes or if it's non-trivial for C++), the caller allocates space on its stack and passes a **hidden pointer** to this space, usually in `%rdi` (shifting other arguments). The callee then writes the return value to this memory location.

---

#### 2. Register Preservation (Caller-Saved vs. Callee-Saved)

Registers are categorized based on whether the **caller** (the function making the call) or the **callee** (the function being called) is responsible for preserving their values across a function call.

* **Caller-Saved (Volatile/Scratch) Registers:**
* `%rax`, `%rdi`, `%rsi`, `%rdx`, `%rcx`, `%r8`, `%r9`, `%r10`, `%r11`
* `%xmm0` through `%xmm15` (all XMM registers)
* These registers can be freely modified by the called function. If the calling function needs their values after the call returns, it must **save them to the stack before the call** and restore them afterward. `%rax` is often used for return values.
* **Callee-Saved (Non-Volatile) Registers:**
* `%rbx`, `%rbp`, `%rsp`, `%r12`, `%r13`, `%r14`, `%r15`
* If a called function intends to use any of these registers, it **must save their original values** (typically by pushing them onto the stack) at the beginning of the function (the "prologue") and **restore them** before returning (the "epilogue"). This ensures the caller's state is preserved.

---

#### 3. Stack Layout and Alignment

The stack grows downwards (from higher memory addresses to lower ones).

* **$16$-Byte Alignment:** A critical rule is that the **stack pointer (`%rsp`) must be $16$-byte aligned immediately before any `call` instruction.**
    * When a `call` instruction is executed, it pushes the $8$-byte return address onto the stack, which means `%rsp` becomes $8$-byte aligned *inside* the called function.
    * Therefore, if a function needs to make further calls or use $16$-byte aligned data (common for SIMD operations), it must adjust `%rsp` by an additional $8$ bytes (or a multiple of $16$) to restore $16$-byte alignment before making its own calls.
* **Stack Frame:** Functions typically set up a stack frame. While `%rbp` (base pointer) is often used as a frame pointer for easier access to local variables and arguments, its use is **optional** in x86-64. Many compilers optimize by directly using `%rsp` relative addressing.

---

#### 4. The Red Zone 🔴

* The SysV AMD64 ABI defines a **$128$-byte "red zone"** immediately below the current stack pointer (`%rsp`).
* This area is **reserved and guaranteed not to be clobbered** by signal or interrupt handlers.
* This allows **leaf functions** (functions that do not call other functions) to use this $128$-byte space for temporary local variables without needing to explicitly adjust `%rsp`. This saves instructions and can improve performance.
* **Important Caveat:** This "red zone" guarantee **does not apply to kernel code** or when dealing with interrupts/signals, as the kernel cannot trust user-space stack conventions. Kernel code is typically compiled with `-mno-red-zone`.

---

#### 5. Data Type Representation

The ABI defines the standard sizes and alignments for fundamental data types:

* `char`: $1$ byte
* `short`: $2$ bytes
* `int`: $4$ bytes
* `long`: $8$ bytes
* `long long`: $8$ bytes
* Pointers: $8$ bytes
* `float`: $4$ bytes
* `double`: $8$ bytes
* `long double`: typically $16$ bytes (often $80$-bit extended precision padded to $16$ bytes)

Structures and unions have specific rules for their layout and padding to ensure proper alignment and consistent access.

---

### Why is it Important? 🤔

Understanding the SysV AMD64 ABI is crucial for:

* **Interoperability:** Allows code compiled by different compilers or written in different languages (e.g., C, C++, Rust, assembly) to call each other's functions.
* **Low-Level Debugging:** Helps in understanding crash dumps, stack traces, and debugger output.
* **Assembly Programming:** Essential for writing correct and efficient assembly functions that can be called from C/C++ or other high-level languages.
* **Operating System Development:** Fundamental for kernel development, system calls, and handling interrupts.

In essence, the SysV AMD64 ABI provides the glue that allows different pieces of compiled software to work together seamlessly on Linux and other Unix-like $64$-bit systems.