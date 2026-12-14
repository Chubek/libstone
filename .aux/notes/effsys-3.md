Effect systems and effect handlers are concepts in programming language theory (PLT) that deal with managing and reasoning about the side effects of computations. Here's an explanation of both:

---

### **Effect Systems**

An **effect system** is a formal mechanism for tracking and controlling the side effects of programs during their execution. Side effects refer to behaviors of functions that go beyond producing a return value—such as modifying global state, performing I/O operations, throwing exceptions, or interacting with external systems.

Effect systems extend type systems to annotate and track these effects explicitly, enabling:

1. **Static Analysis**: By describing the effects of functions in types, compilers or tools can analyze the program's behavior and ensure correctness without running the code.
2. **Safety**: Effect systems can help prevent unintended side effects by enforcing constraints on what a function can do.
3. **Readability**: Effect annotations make the impact of a function clear to the programmer, improving overall code documentation and maintainability.

In effect systems, the type of a function often includes both:
- The type of values it produces.
- The effects it may perform.

For example, a function might have a type like:
```haskell
readFile :: FilePath -> IO String
```
Here, `IO` indicates an effect (interaction with the filesystem).

---

### **Effect Handlers**

**Effect handlers** are a specific approach to implementing and managing effects in programming languages. They provide a structured way to define, compose, and control effects, offering flexibility in how effects are handled.

Effect handlers are often used in languages and frameworks that support *algebraic effects*—a model where effects are described as operations that can be invoked and handled independently of the underlying system.

Key ideas in effect handlers:
1. **Effect Definitions**:
- Effects are declared as operations, such as `readFile` or `sendEmail`.
- These operations are abstract; they don't specify *how* the effect is implemented.

2. **Handling Effects**:
   - An *effect handler* provides the implementation for the operations defined in an effect.
   - Handlers can intercept and control the flow of effects, enabling customization.
   - For instance, you might define one handler to log operations and another to cache results.

3. **Composability**:
   - Handlers can be combined, enabling modular and reusable effect management.
   - This is particularly useful in functional programming, where immutability is emphasized.

An example in pseudocode:
```pseudo
operation Print(msg: String)

handler ConsolePrinter {
  handle Print(msg: String) {
    console.log(msg)
  }
}

handler Logger {
  handle Print(msg: String) {
    logToFile(msg)
  }
}
```
Here, `Print` is an abstract operation, and `ConsolePrinter` and `Logger` are effect handlers that provide different implementations.

---

### **Relationship Between Effect Systems and Effect Handlers**

- Effect handlers are **a subset of effect systems**. They are one strategy for implementing effect systems, particularly for languages that use algebraic effects.
- While effect systems focus on tracking effects at the type level, effect handlers focus on *how* to implement and control those effects.
- Think of effect systems as a high-level theory or framework for reasoning about effects, and effect handlers as a practical tool for managing them in code.

---

### **Use Cases**
- **Effect Systems**: Useful in languages like Haskell, where effects (like `IO`, `State`, `Maybe`) are explicitly modeled in types.
- **Effect Handlers**: Popular in languages with support for algebraic effects, such as Eff, Koka, or experimental branches of OCaml.

Both concepts are powerful tools for building robust, modular, and predictable software systems, particularly in functional programming and language design.