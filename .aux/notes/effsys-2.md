In **Programming Language Theory (PLT)**, **effect systems** and **effect handlers** are concepts related to managing computational effects (e.g., state, I/O, exceptions, concurrency) in a structured way.

### **1. Effect Systems**
An **effect system** is a static (compile-time) mechanism for tracking and controlling side effects in a program. It extends type systems to track not just the types of values but also the kinds of effects computations may have.

#### **Key Properties:**
- **Effect annotations**: Functions are annotated with the effects they perform (e.g., `IO`, `State`, `Exception`).
- **Compositionality**: Effects compose predictably (e.g., sequencing two stateful computations results in a stateful computation).
- **Polymorphism**: Some effect systems support effect polymorphism (e.g., a function may be generic over effects).

#### **Example (Pseudo-Code):**
```haskell
-- A function that reads a file (has an IO effect)
readFile : String -> {IO} String

-- A function that updates state (has a State effect)
increment : Int -> {State Int} ()
```
Here, `{IO}` and `{State Int}` are effect annotations.

#### **Use Cases:**
- **Functional languages** (e.g., Haskell with monads, Koka, Eff).
- **Verification** (ensuring a function doesn’t perform unwanted effects).
- **Optimization** (knowing a computation is pure allows for aggressive optimizations).

---

### **2. Effect Handlers**
An **effect handler** is a dynamic (runtime) mechanism for interpreting and modularly controlling effects. It allows programmers to define how effects should be executed, similar to exception handlers but generalized to arbitrary effects.

#### **Key Properties:**
- **Delimited control**: Handlers can resume computations (unlike exceptions, which abort).
- **Modularity**: Different handlers can interpret the same effect in different ways.
- **First-class effects**: Effects can be treated as values.

#### **Example (Pseudo-Code):**
```ocaml
-- Define an effect (e.g., non-determinism)
effect Choose : Bool

-- A function using the effect
xor : {Choose} Bool
xor = if perform Choose then not (perform Choose) else False

-- A handler that interprets Choose as returning all possibilities
handle xor with
| perform Choose k -> k true @ k false  -- "k" is the continuation
```
Here, the handler runs `xor` with `Choose` returning both `true` and `false`, collecting all possible results.

#### **Use Cases:**
- **Domain-specific interpreters** (e.g., probabilistic programming, transactions).
- **Asynchronous programming** (handling async/await effects).
- **Testing** (mocking effects like network calls).

---

### **Are Effect Handlers a Subset of Effect Systems?**
No, they are **complementary** but distinct concepts:
- **Effect systems** are static (compile-time) and track effects.
- **Effect handlers** are dynamic (runtime) and interpret effects.

However, some languages (e.g., **Koka**, **Eff**) combine both:
- The **effect system** ensures effects are well-typed.
- The **effect handlers** provide modular implementations.

#### **Comparison Table:**
| Feature          | Effect Systems          | Effect Handlers         |
|------------------|-------------------------|-------------------------|
| **Purpose**      | Track effects statically | Interpret effects dynamically |
| **Mechanism**    | Type annotations        | Delimited continuations |
| **Phase**        | Compile-time            | Runtime                 |
| **Example Use**  | Enforcing purity        | Mocking I/O in tests    |

### **Conclusion**
- **Effect systems** help reason about effects at compile time.
- **Effect handlers** allow flexible runtime management of effects.
- They can be used together for both safety and modularity.

Would you like a deeper dive into any particular aspect?