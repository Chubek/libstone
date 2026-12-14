Will Byrd, Daniel Friedman, "The Most Beautiful Program":

```scheme
(define eval-expr
  (λ (expr env)
    (pattern-match expr
      [,x (when (symbol? x))
        (env x)]
      [(λ (,x) ,body)
         (λ (arg)
           (eval-expr body (λ (y)
                             (if (eq? x y)
                                 arg
                                 (env y)))))]
      [(,rator ,rand)
         ((eval-expr rator env)
          (eval-expr rand env))])))
      
```

====

### Translation to Sequent Calculus  
The Scheme evaluator can be represented in **sequent-style propositional logic** via Curry-Howard correspondence. Below is the translation using inference rules. Environments ($\Gamma$) are typing contexts, expressions are propositions, and evaluation is proof derivation.

---

#### **Core Judgments**  
- **Environment $\Gamma$**: Typing context mapping symbols to types  
- **Evaluation $\Gamma \vdash e \Downarrow v$**: "Under $\Gamma$, expression $e$ evaluates to value $v$"  
- **Values**:  
  - $c$: Closure values (e.g., $\langle \lambda x. body, \Gamma \rangle$)  
  - $x$: Variable values  

---

### **Sequent Calculus Rules**  
#### 1. **Variable Lookup** (Corresponds to `(env x)`)  
$$
\infer{\Gamma \vdash x \Downarrow v}{
  x{:}A \in \Gamma & \Gamma \vdash A \equiv v
}\ \text{(Var)}  
$$  
*If $x$ has type $A$ in $\Gamma$ and $A$ evaluates to $v$, then $x$ evaluates to $v$.*

---

#### 2. **Lambda Abstraction** (Corresponds to `(λ (,x) ,body)`)  
$$
\infer{\Gamma \vdash (\lambda x. body) \Downarrow \langle \lambda x. body, \Gamma \rangle}{
  \Gamma, x{:}A \vdash body \Downarrow B
}\ \text{(Lam)}  
$$  
*Lambda evaluates to a closure capturing $\Gamma$ and its body's evaluation under $\Gamma$ extended with $x$.*

---

#### 3. **Closure Application** (Corresponds to environment extension in `(if (eq? x y) arg (env y)`)  
$$
\infer{\Gamma \vdash \text{closure} \Downarrow B}{
  \Gamma \vdash c \equiv \langle \lambda x. body, \Gamma' \rangle &
  \Gamma \vdash \mathit{arg} \Downarrow A &
  \Gamma', x{:}A \vdash body \Downarrow B
}\ \text{(ClosApp)}  
$$  
*Applying closure $c$ to argument $\mathit{arg}$ evaluates $body$ under $\Gamma'$ extended with $x{:}A$.*

---

#### 4. **Function Application** (Corresponds to `((eval-expr rator env) (eval-expr rand env))`)  
$$
\infer{\Gamma \vdash (e_1\ e_2) \Downarrow B}{
  \Gamma \vdash e_1 \Downarrow A \to B &
  \Gamma \vdash e_2 \Downarrow A
}\ \text{(App)}  
$$  
*If $e_1$ evaluates to a function $A \to B$ and $e_2$ evaluates to $A$, then $(e_1\ e_2)$ evaluates to $B$.*

---

### **Key Properties**  
1. **Structural Correspondence**:  
   - **Pattern matching** ↔ **Sequent left-rules**  
   - **Closures** ↔ **Embedded sequents** ($\Gamma', x{:}A \vdash \cdots$)  
   - **Environment chaining** ↔ **Context extension** ($\Gamma, x{:}A$)  

2. **Computational Meaning**:  
   - **Proof search** = Evaluation  
     - Successful derivation ⇔ Program evaluates without errors  
     - Cut rule ⇔ Substitution/computation step  

3. **Lexical Scoping**:  
   Captured via **persistent $\Gamma$ in closures**:  
   $$
   \infer{\Gamma \vdash (\lambda x. body) \Downarrow \langle \lambda x. body, \color{red}{\Gamma} \rangle}{}
   $$  
   (The closure stores $\Gamma$ at definition time, not call time.)

---

### **Example: Evaluating `((λ (x) x) (λ (y) y)`**  
**Sequent Derivation**:  
1. **Lam** for outer lambda:  
   $$
   \infer{\emptyset \vdash (\lambda x. x) \Downarrow \langle \lambda x. x, \emptyset \rangle}{
     x{:}A \vdash x \Downarrow A
   }
   $$  
2. **Lam** for argument:  
   $$
   \infer{\emptyset \vdash (\lambda y. y) \Downarrow \langle \lambda y. y, \emptyset \rangle}{}
   $$  
3. **App** rule:  
   $$
   \infer{\emptyset \vdash ((\lambda x. x)\ (\lambda y. y)) \Downarrow \langle \lambda y. y, \emptyset \rangle}{
     \emptyset \vdash (\lambda x. x) \Downarrow (A \to A) &
     \emptyset \vdash (\lambda y. y) \Downarrow A
   }
   $$  
4. **ClosApp** resolves $A$:  
   $$
   \infer{x{:}A \vdash x \Downarrow A}{
     \infer{A \equiv A}{}
   }
   $$  
*Result*: Identity closure $\langle \lambda y. y, \emptyset \rangle$.  

---

### **Why This Works**  
- **Referential transparency** (established earlier) ensures evaluation is proof-preserving.  
- **Pattern cases** map directly to sequent rules:  
  - `symbol?` ↔ Atomic propositions  
  - `λ` ↔ Implication introduction  
  - Application ↔ Implication elimination  
- Environment handling ↔ **Structural rules** (weakening, contraction).  

This formalizes the Scheme program as a **logic for computation**.
