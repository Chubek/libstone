# LISP Meta-circular Interpreter as Sequent Calculus Proofs

## Type System and Propositions

First, we establish the correspondence between LISP values and logical propositions:

```
Expr ::= Atom | List | Lambda | Application
Env  ::= [] | (Var : Val) :: Env
Val  ::= Atom | Closure(Lambda, Env)
```

Under Curry-Howard:
- `Expr` corresponds to proposition types
- `Env` corresponds to assumption contexts (Γ)
- `Val` corresponds to proof terms
- Evaluation corresponds to proof normalization

## Core Sequent Rules

### Identity Rule (Variable Lookup)
```
Γ, x : A ⊢ x : A
─────────────────── (Id)
lookup(x, Γ) = A
```

**LISP Implementation:**
```lisp
(define (lookup var env)
  (cond ((null? env) 'unbound)
        ((eq? var (caar env)) (cdar env))
        (else (lookup var (cdr env)))))
```

### Weakening Rule (Environment Extension)
```
Γ ⊢ e : A
─────────────────── (Weak)
Γ, x : B ⊢ e : A
```

### Cut Rule (Beta Reduction)
```
Γ ⊢ f : A → B    Γ ⊢ a : A
─────────────────────────── (Cut)
Γ ⊢ (f a) : B
```

## Meta-circular Interpreter as Proof System

### Evaluation Judgment: `Γ ⊢ e ⇓ v`

#### Atom Evaluation
```
─────────────────── (Eval-Atom)
Γ ⊢ atom ⇓ atom
```

**LISP Proof Term:**
```lisp
(define (eval-atom atom env)
  atom)  ; Identity proof
```

#### Variable Evaluation  
```
lookup(x, Γ) = v
─────────────────── (Eval-Var)
Γ ⊢ x ⇓ v
```

**LISP Proof Term:**
```lisp
(define (eval-var var env)
  (lookup var env))  ; Proof by assumption
```

#### Lambda Abstraction (Introduction Rule)
```
─────────────────────────────── (Eval-Lambda)
Γ ⊢ (lambda (x) e) ⇓ ⟨λx.e, Γ⟩
```

**LISP Proof Term:**
```lisp
(define (eval-lambda params body env)
  (list 'closure params body env))  ; Proof construction
```

#### Application (Elimination Rule)
```
Γ ⊢ f ⇓ ⟨λx.e, Γ'⟩    Γ ⊢ a ⇓ v    Γ', x : v ⊢ e ⇓ w
────────────────────────────────────────────────────── (Eval-App)
Γ ⊢ (f a) ⇓ w
```

**LISP Proof Term:**
```lisp
(define (eval-app func arg env)
  (let ((f-val (eval func env))
        (a-val (eval arg env)))
    (if (and (pair? f-val) (eq? (car f-val) 'closure))
        (let ((params (cadr f-val))
              (body (caddr f-val))  
              (closure-env (cadddr f-val)))
          (eval body (cons (cons (car params) a-val) closure-env)))
        (error "Not a function"))))
```

#### List Evaluation (Structural Rule)
```
Γ ⊢ e₁ ⇓ v₁    ...    Γ ⊢ eₙ ⇓ vₙ
─────────────────────────────────── (Eval-List)
Γ ⊢ (e₁ ... eₙ) ⇓ (v₁ ... vₙ)
```

## Complete Meta-circular Interpreter

The main evaluation function as a proof normalization procedure:

```lisp
(define (eval expr env)
  (cond
    ;; Proof by reflexivity (atoms are normal forms)
    ((atom? expr) 
     expr)
    
    ;; Proof by assumption (variable lookup)
    ((symbol? expr) 
     (lookup expr env))
    
    ;; Proof construction (lambda introduction)
    ((and (pair? expr) (eq? (car expr) 'lambda))
     (list 'closure (cadr expr) (caddr expr) env))
    
    ;; Proof by modus ponens (application)
    ((pair? expr)
     (let ((func (car expr))
           (args (cdr expr)))
       (cond
         ;; Special forms (logical connectives)
         ((eq? func 'quote)
          (car args))
         
         ((eq? func 'if)
          (if (eval (car args) env)
              (eval (cadr args) env)
              (eval (caddr args) env)))
         
         ((eq? func 'define)
          (set! env (cons (cons (car args) (eval (cadr args) env)) env))
          (car args))
         
         ;; Function application (cut rule)
         (else
          (apply-function (eval func env) 
                         (map (lambda (arg) (eval arg env)) args)
                         env)))))
    
    (else (error "Invalid expression"))))

;; Application as proof composition
(define (apply-function func args env)
  (cond
    ((and (pair? func) (eq? (car func) 'closure))
     (let ((params (cadr func))
           (body (caddr func))
           (closure-env (cadddr func)))
       (eval body (extend-env params args closure-env))))
    
    ;; Primitive functions as axioms
    ((procedure? func)
     (apply func args))
    
    (else (error "Not a function"))))

;; Environment extension (weakening rule)
(define (extend-env params args env)
  (if (null? params)
      env
      (cons (cons (car params) (car args))
            (extend-env (cdr params) (cdr args) env))))
```

## Logical Interpretation

Under Curry-Howard isomorphism:

1. **Types as Propositions**: Each LISP expression type corresponds to a logical proposition
2. **Programs as Proofs**: The interpreter constructs proofs of evaluation judgments  
3. **Evaluation as Normalization**: Running the interpreter normalizes proofs to canonical forms
4. **Environment as Context**: Variable bindings correspond to assumptions in the proof context

### Proof Invariants

The interpreter maintains these proof-theoretic properties:

- **Soundness**: If `Γ ⊢ e ⇓ v` is derivable, then evaluation terminates with value `v`
- **Completeness**: If evaluation terminates, then there exists a derivation of `Γ ⊢ e ⇓ v`  
- **Cut Elimination**: Function application can be reduced to direct substitution
- **Consistency**: No expression evaluates to contradictory values

This meta-circular interpreter thus serves as both a computational device and a proof system, demonstrating the deep connection between computation and logic through the Curry-Howard correspondence.
