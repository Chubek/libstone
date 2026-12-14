Racket has a **very large standard library**, so listing *every* built-in would be overwhelming. Instead, here's a curated list of the **big, important, frequently used built-in functions and forms** in **core Racket**, organized by category. This focuses on:

* Core forms and functions
* Common procedures for functional programming
* IO, strings, symbols, numbers, lists, vectors, etc.
* Language features like modules, contracts, and macros

---

## 🧠 **Core Syntax (Special Forms / Macros)**

These are part of the Racket language itself:

* `define`, `define-syntax`, `define-values`
* `lambda`, `case-lambda`
* `if`, `cond`, `when`, `unless`
* `let`, `let*`, `letrec`, `letrec*`, `let-values`
* `begin`, `begin0`
* `quote`, `quasiquote`, `unquote`, `unquote-splicing`
* `set!`
* `and`, `or`, `not`
* `#:keyword` – keyword argument system
* `require`, `provide` – module imports/exports
* `module`, `module+`, `module*`, `submod`
* `syntax-rules`, `syntax-case` – macro systems
* `with-handlers`, `raise`, `error`, `assert`

---

## 📦 **Modules & Language System**

* `#lang` – language declaration
* `require`, `provide`, `module`, `submod`
* `current-namespace`, `eval`
* `dynamic-require`, `namespace-variable-value`

---

## 📚 **Data Structures: Lists, Vectors, Hashes**

### Lists

* `cons`, `car`, `cdr`, `null`, `null?`, `pair?`
* `list`, `list?`, `length`, `append`, `reverse`, `map`, `for-each`
* `member`, `memq`, `memv`, `assoc`, `assq`, `assv`
* `foldl`, `foldr`, `filter`, `ormap`, `andmap`
* `remove`, `partition`, `take`, `drop`, `takef`, `dropf`, `split-at`

### Vectors

* `vector`, `vector?`, `make-vector`, `vector-length`, `vector-ref`, `vector-set!`
* `vector-map`, `vector->list`, `list->vector`, `vector-copy`

### Hash Tables

* `make-hash`, `hash`, `hash?`
* `hash-ref`, `hash-set`, `hash-remove`
* `for/hash`, `in-hash`, `in-hash-keys`, `in-hash-values`

---

## 🔢 **Numbers and Arithmetic**

* `+`, `-`, `*`, `/`, `modulo`, `remainder`, `quotient`, `abs`, `expt`
* `=`, `<`, `>`, `<=`, `>=`
* `number?`, `integer?`, `real?`, `rational?`, `complex?`, `exact?`, `inexact?`
* `floor`, `ceiling`, `round`, `truncate`
* `gcd`, `lcm`
* `random`, `exact->inexact`, `inexact->exact`

---

## 📖 **Strings and Characters**

* `string`, `string?`, `make-string`, `string-length`, `string-ref`, `string-set!`
* `string-append`, `substring`, `string-copy`, `string->list`, `list->string`
* `string=?`, `string-ci=?`, `string<?`, `string-ci<?`, etc.
* `format`, `printf`, `fprintf`, `display`, `write`, `write-string`

---

## 🔤 **Symbols & Identifiers**

* `symbol?`, `string->symbol`, `symbol->string`, `gensym`, `quote`

---

## 💬 **Booleans, Equality, and Predicates**

* `#t`, `#f`, `boolean?`, `not`, `and`, `or`
* `equal?`, `eq?`, `eqv?`

---

## 🧰 **Functions and Procedures**

* `apply`, `call-with-current-continuation` (or `call/cc`), `values`, `call-with-values`
* `procedure?`, `arity-includes?`

---

## 🖋️ **Macros and Syntax**

* `syntax`, `datum->syntax`, `syntax->datum`
* `syntax-case`, `syntax-rules`, `define-syntax`, `with-syntax`, `syntax-parse`

---

## 📄 **Input/Output**

* `read`, `write`, `display`, `newline`, `printf`, `format`, `open-input-file`, `open-output-file`
* `with-input-from-file`, `with-output-to-file`
* `port?`, `input-port?`, `output-port?`

---

## 🔄 **Iteration and Comprehensions**

* `for`, `for/list`, `for/vector`, `for/hash`, `for/first`, `for/fold`
* `in-range`, `in-list`, `in-vector`, `in-hash`, `in-naturals`, etc.

---

## 🔐 **Contracts, Types, Assertions**

* `contract`, `define/contract`, `provide/contract`
* `assert`, `check-arg`, `struct`, `predicate` generation

---

## 🧱 **Structures and Objects**

* `struct`, `make-struct-type`, `make-struct-field-accessor`, etc.
* `object`, `class`, `interface`, `send`, `define/public`

---

## 📜 **Miscellaneous**

* `eval`, `load`, `exit`, `current-directory`, `current-input-port`, etc.
* `parameterize`, `make-parameter`, `current-parameterization`
* `sleep`, `time`, `current-seconds`, `current-inexact-milliseconds`

---

## 📦 Handy Libraries (some built-in, others `require`able)

* `(racket list)` – for extended list functions
* `(racket vector)` – vector utils
* `(racket string)` – string functions
* `(racket hash)` – hash table tools
* `(racket match)` – pattern matching
* `(racket/set)` – sets
* `(racket/dict)` – generic dict interface

---

Would you like this in a reference table or as a printable cheat sheet?

