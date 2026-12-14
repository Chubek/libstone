“Dispatch” is just *how your interpreter jumps to the next instruction*. There isn’t one canonical list, but in practice VM designers keep coming back to a small family of patterns.

Below is a **complete, practical taxonomy**—from simplest to fastest—with examples and when they’re actually used.

---

# 🧭 1. Switch-based dispatch (baseline)

### Idea

Read opcode → `switch(op)` → execute case.

```c
while (1) {
    switch (*ip++) {
        case OP_ADD:
            sp[-2] += sp[-1]; sp--;
            break;

        case OP_PRINT:
            printf("%d\n", sp[-1]);
            break;

        case OP_HALT:
            return;
    }
}
```

### Properties

* ✅ Portable (standard C)
* ❌ Branch-heavy (slow)
* ❌ Hard for CPU to predict

### Used in

* Simple interpreters
* Debug builds
* Early versions of CPython

---

# 🧭 2. Token-threaded (table dispatch)

### Idea

Opcode indexes into a function table.

```c
dispatch[*ip++]();
```

### Properties

* ✅ Compact bytecode
* ✅ Cleaner than switch
* ❌ Function call overhead
* ❌ Still indirect branch

### Mental model

```
token → lookup → call
```

---

# 🧭 3. Direct-threaded (computed goto)

### Idea

Instruction stream contains **code addresses**.

```c
goto *(*ip++);
```

### Properties

* ✅ Very fast (no lookup)
* ✅ Good branch prediction
* ❌ GCC/Clang extension (not standard C)

### Mental model

```
pointer → jump
```

---

# 🧭 4. Indirect-threaded

### Idea

Instruction points to a struct that contains a code pointer.

```c
goto *((*ip++)->code);
```

### Properties

* ❌ Extra indirection (slower than direct)
* ✅ Flexible (can attach metadata)

### Mental model

```
pointer → struct → code → jump
```

---

# 🧭 5. Subroutine-threaded (call-threaded)

### Idea

Each instruction is a real function call.

```c
void add() { ... }

program[ip++]();  // calls add()
```

### Properties

* ✅ Simple
* ❌ Very slow (call/return overhead)
* ❌ Trashes instruction cache

### Used in

* Some old Forth systems
* Naive interpreters

---

# 🧭 6. Inline-threaded / bytecode with operands

### Idea

Opcode + inline data:

```c
OP_PUSH, 42
```

Interpreter:

```c
case OP_PUSH:
    *sp++ = *ip++;
```

### Properties

* ✅ Compact + flexible
* ✅ Real-world standard
* ❌ Still depends on dispatch method (switch/threaded/etc.)

👉 This is usually *combined* with another dispatch method.

---

# 🧭 7. Direct-threaded with inline operands

### Idea

Hybrid of (3) + (6)

```c
push:
    *sp++ = *(int*)ip;
    ip += sizeof(int);
    goto *(*ip++);
```

### Properties

* ✅ Very fast
* ✅ Used in high-performance interpreters

---

# 🧭 8. Superinstructions

### Idea

Combine common instruction sequences:

```
LOAD; LOAD; ADD → LOAD_LOAD_ADD
```

### Properties

* ✅ Fewer dispatches → big speedup
* ❌ Larger instruction set
* ❌ More complex compiler

### Used in

* Modern VMs
* LuaJIT-style optimizations

---

# 🧭 9. Inline caching (dispatch + specialization)

### Idea

Cache the result of a dynamic lookup at the call site.

Example:

```c
obj.method()
```

Becomes:

```
if (cached_type == obj.type)
    fast_call();
else
    slow_lookup();
```

### Properties

* ✅ Huge speedups for dynamic languages
* ❌ More complexity

---

# 🧭 10. Polymorphic inline caches (PICs)

### Idea

Cache multiple types instead of one.

### Properties

* ✅ Handles real-world polymorphism
* Used in JS engines, Python, etc.

---

# 🧭 11. JIT dispatch (no interpreter loop)

### Idea

Compile bytecode → native machine code.

### Properties

* ✅ Fastest possible
* ❌ Complex
* ❌ Startup overhead

### Used in

* V8 JavaScript engine
* HotSpot JVM

---

# 🧭 12. Direct-call threaded (function pointer in stream)

### Idea

Like direct-threaded, but using function pointers instead of labels:

```c
((void(*)())*ip++)();
```

### Properties

* Portable-ish
* Slower than computed goto

---

# 🧭 13. Continuation-passing / trampoline

### Idea

Each instruction returns the next instruction.

```c
ip = instr(ip);
```

### Properties

* Functional style
* Rare in production VMs
* Useful in compilers / transformations

---

# ⚖️ Big-picture comparison

| Method              | Speed | Portability | Complexity |
| ------------------- | ----- | ----------- | ---------- |
| Switch              | ❌     | ✅           | ✅          |
| Token-threaded      | ❌     | ✅           | ✅          |
| Indirect-threaded   | ⚠️    | ⚠️          | ⚠️         |
| Direct-threaded     | ✅     | ❌           | ⚠️         |
| Subroutine-threaded | ❌     | ✅           | ✅          |
| Superinstructions   | ✅✅    | ⚠️          | ❌          |
| Inline caching      | ✅✅    | ⚠️          | ❌          |
| JIT                 | 🚀    | ❌           | 🚀🚀       |

---

# 🧠 What actually matters

In real systems, you don’t pick just one:

Typical evolution:

```
switch
 → token-threaded
 → direct-threaded
 → + superinstructions
 → + inline caching
 → JIT
```

---

# 🧩 Practical advice (for your kind of projects)

Given you’re building systems-level tools:

* Start with:

  * token-threaded or switch (fast to build)

* Move to:

  * direct-threaded (big win, low effort)

* Then:

  * inline operands + superinstructions

* Only consider JIT if:

  * dispatch is proven bottleneck

---

If you want, I can:

* build a **single VM that supports multiple dispatch modes**
* show **benchmarks between them**
* or design a **Sea-of-Nodes IR interpreter with threaded dispatch**
