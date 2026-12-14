To construct the parsing table for an LL(1) parser, we need **FIRST** and **FOLLOW** sets. These sets enable the parser to make deterministic decisions using a 1-token lookahead. Below is a step-by-step explanation of how to compute them, using the example grammar:

```
E  → T E'       [Production 1]
E' → + E        [Production 2]
E' → ε          [Production 3]
T  → n          [Production 4]
```

**Start symbol**: `E` (augmented with `S' → E $$` for parsing, but omitted here for simplicity).

---

### Step 1: Compute FIRST Sets
**FIRST(X)** is the set of terminals that can appear at the start of any string derived from `X`. If `X` can derive `ε`, include `ε`.

#### Rules:
1. **Terminals**:  
`FIRST(terminal) = {terminal}`  
Example: `FIRST(n) = {n}`, `FIRST(+) = {+}`.

2. **Non-terminals**: For `A → α`:  
- If `α` starts with a terminal `a`, add `a` to `FIRST(A)`.  
- If `α` starts with a non-terminal `B`, add `FIRST(B)` (excluding `ε`) to `FIRST(A)`.  
- If `B` can derive `ε`, continue to the next symbol in `α`.  
- If all symbols in `α` derive `ε`, add `ε` to `FIRST(A)`.  
- For `A → ε`, add `ε` to `FIRST(A)`.

#### Iterative Computation:
1. Initialize:  
```
FIRST(E) = {}, FIRST(E') = {}, FIRST(T) = {}
   ```

2. Process productions until no changes:  
   - **Production 4**: `T → n`  
     → `FIRST(T) = {n}`  
   - **Production 3**: `E' → ε`  
→ `FIRST(E') = {ε}`  
   - **Production 2**: `E' → + E`  
→ Add `FIRST(+) = {+}` → `FIRST(E') = {+, ε}`  
   - **Production 1**: `E → T E'`  
→ Add `FIRST(T) = {n}` (exclude `ε` since `T` doesn’t derive `ε`) → `FIRST(E) = {n}`  

**Result**:  
```
FIRST(E)  = {n}
FIRST(E') = {+, ε}
FIRST(T)  = {n}
```

---

### Step 2: Compute FOLLOW Sets
**FOLLOW(A)** is the set of terminals that can appear immediately after `A` in any sentential form. Includes `$` (end marker) for the start symbol.

#### Rules:
1. **Start symbol**: `FOLLOW(S) = {$}`.  
2. **Production `A → αBβ`**:  
   - Add `FIRST(β)` (excluding `ε`) to `FOLLOW(B)`.  
   - If `β` derives `ε` (or `β` is absent), add `FOLLOW(A)` to `FOLLOW(B)`.  
3. **Production `A → αB`**:  
   - Add `FOLLOW(A)` to `FOLLOW(B)`.

#### Iterative Computation:
1. Initialize:  
   ```
   FOLLOW(E)  = {$}      // Start symbol
   FOLLOW(E') = {}
FOLLOW(T)  = {}
```

2. Process productions until no changes:  
- **Production 1**: `E → T E'`  
     - For `T`:  
       - Suffix is `E'` → `FIRST(E') = {+}` (exclude `ε`).  
       - Since `E'` can be `ε`, add `FOLLOW(E) = {$}`.  
→ `FOLLOW(T) = {+, $}`  
- For `E'`:  
       - No suffix → add `FOLLOW(E) = {$}` → `FOLLOW(E') = {$}`  
- **Production 2**: `E' → + E`  
     - For `E`:  
       - Suffix is absent → add `FOLLOW(E') = {$}` → `FOLLOW(E) = {$, ...}` (no change)  
- **Production 3**: `E' → ε` → Nothing to add.  
   - **Production 4**: `T → n` → Nothing to add.  

**Result**:  
```
FOLLOW(E)  = {$}
FOLLOW(E') = {$}
FOLLOW(T)  = {+, $}
```

---

### Step 3: Construct Parsing Table
The table `parse_tab[non_terminal, terminal]` is built using:

#### Rules:
For each production `A → α`:  
1. **Terminals in `FIRST(α)`**:  
Add `A → α` to `parse_tab[A, a]` for all `a ∈ FIRST(α)` (if `a ≠ ε`).  
2. **`ε` in `FIRST(α)`**:  
Add `A → α` to `parse_tab[A, b]` for all `b ∈ FOLLOW(A)`.  

#### Example Table Construction:
| Production | FIRST(α)      | Action                                 | Table Entries               |
|------------|---------------|----------------------------------------|-----------------------------|
| `E → T E'` | `FIRST(T E') = {n}` | Add to `E` row for `n`     | `parse_tab[E, n] = prod 1`  |
| `E' → + E` | `FIRST(+ E) = {+}`  | Add to `E'` row for `+`    | `parse_tab[E', +] = prod 2` |
| `E' → ε`   | `{ε}`         | Add for `b ∈ FOLLOW(E') = {$}` | `parse_tab[E', $] = prod 3` |
| `T → n`    | `FIRST(n) = {n}`    | Add to `T` row for `n`     | `parse_tab[T, n] = prod 4`  |

#### Final Parsing Table:
| Non-Terminal | `n`     | `+`     | `$`     |
|--------------|---------|---------|---------|
| **`E`**      | prod 1  |         |         |
| **`E'`**     |         | prod 2  | prod 3  |
| **`T`**      | prod 4  |         |         |

---

### Key Notes:
1. **Conflict Check**:  
   If any table cell has >1 production, the grammar is not LL(1).  
2. **Error Handling**:  
   Empty cells denote syntax errors (e.g., `parse_tab[E, +] = error`).  
3. **LL(1) Requirements**:  
   - No left recursion.  
   - Deterministic predictions (resolved via `FIRST`/`FOLLOW`).  

By computing `FIRST` and `FOLLOW` sets, we systematically derive the parsing table, enabling the recursive-descent parser to operate deterministically with 1-token lookahead.