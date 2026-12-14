APL (A Programming Language) is a high-level, array-oriented language invented by **Kenneth E. Iverson** in the 1960s. It is known for:

* **Concise, symbolic notation**
* **Powerful array operations**
* **Heavy use of non-ASCII symbols**

It was originally designed as a mathematical notation and later evolved into an executable language.

---

### **Key Features**

* **Everything is an array** (scalars are rank-0 arrays).
* **Operators are functions**, mostly **unary (monadic)** or **binary (dyadic)**.
* **Tacit programming**: functional style, avoids naming intermediate values.
* **Glyph-heavy** syntax: uses unique symbols to represent operations.

---

### **Basic Syntax and Semantics**

APL programs are expressions made of:

* **Functions** (verbs): `+ - × ÷ ⍴ ⌽ ⍳ ↑ ↓`
* **Operators** (adverbs): `/ ⌿ \ ⍀ ∘ .`
* **Arrays**: literals or results of expressions

**Examples:**

```apl
1 + 2         ⍝ scalar addition → 3
1 2 3 + 4     ⍝ vector addition → 5 6 7
⍴ 2 3 4       ⍝ shape function → 3-element vector
3 3 ⍴ ⍳9       ⍝ reshape 0..8 into 3x3 matrix
+/ 1 2 3 4    ⍝ sum reduction → 10
```

---

### **Common Symbols and Their Meaning**

| Symbol | Name      | Monadic (Unary)        | Dyadic (Binary) |
| ------ | --------- | ---------------------- | --------------- |
| `+`    | Plus      | Identity               | Addition        |
| `-`    | Minus     | Negation               | Subtraction     |
| `×`    | Times     | Sign of                | Multiplication  |
| `÷`    | Divide    | Reciprocal             | Division        |
| `⍴`    | Rho       | Shape                  | Reshape         |
| `⌽`    | Rotate    | Reverse                | Rotate          |
| `↑`    | Take      | First elements         | Take            |
| `↓`    | Drop      | All but first elements | Drop            |
| `⍳`    | Iota      | Index generator        | Index of        |
| `≡`    | Match     | Depth                  | Match (equal)   |
| `≢`    | Tally     | Length                 | Not match       |
| `⌈`    | Ceiling   | Ceiling                | Maximum         |
| `⌊`    | Floor     | Floor                  | Minimum         |
| `/`    | Slash     | Reduce                 | Replicate       |
| `\`    | Backslash | Scan                   | Expand          |
| `.`    | Dot       | Inner/outer product    |                 |

---

### **Examples**

```apl
+/ 1 2 3 4             ⍝ Sum → 10
⍳5                    ⍝ Iota → 0 1 2 3 4
3 4 ⍴ ⍳12              ⍝ Reshape → 3x4 matrix
(1 2 3) + (4 5 6)      ⍝ Vector addition → 5 7 9
(2 3 ⍴ ⍳6) + 10        ⍝ Add scalar to matrix
```

---

### **Execution Model**

* **Right-to-left** evaluation.
* Parentheses group expressions.
* Functions and operators are first-class.

---

### **Modern Dialects**

* **Dyalog APL**: Most widely used today.
* **GNU APL**
* **APL2** (IBM)
* **ngn/apl** (an open-source interpreter)

---

Let me know if you'd like:

* A list of all glyphs with ASCII alternatives.
* Code examples for specific tasks.
* Comparison with languages like J or K.
