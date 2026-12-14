# Perl Syntax: Summary and Disambiguation (`perldoc perlsyn`)

This summary distills the key points, patterns, and ambiguities in Perl syntax as described in `perldoc perlsyn`.

---

## 1. **Program Structure**

- Perl programs: **declarations + statements** (run top to bottom)
- **Free-form:** Whitespace and formatting are mostly stylistic.
- **DWIM Principle:** Syntax is flexible; Perl tries to interpret code as intended.

---

## 2. **Declarations**

| Type            | Need to Declare? | Syntax Example                  | Scope/Timing           |
|-----------------|------------------|---------------------------------|------------------------|
| Variable        | No (except for strict) | `my $x;`                      | Compile & runtime      |
| Subroutine      | Only if used as list op before definition | `sub foo;`    | Compile time           |
| Report format   | Yes              | `format NAME = ... .`           | Compile time           |

- **`my`, `state`, `our`**: Lexical/private variable declarations—scope applies to current block.
- **Subroutine prototypes:** Influence parsing, especially for unary/list context.

---

## 3. **Comments**

- **Line:** Begins with `#`, ends at newline (unless inside string/regex).
- **Block:** POD (`=head1` ... `=cut`), see below.

---

## 4. **Statements**

### **Simple Statement**
- Any expression with side-effects.
- **Semicolon required** unless last in block.

### **Statement Modifiers**

| Modifier | Behavior                                 | Example                               |
|----------|------------------------------------------|---------------------------------------|
| if       | Runs if cond. true                       | `print "hi" if $a`                    |
| unless   | Runs if cond. false                      | `warn unless $ok`                     |
| while    | Repeats while cond. true                 | `say $i++ while $i < 10`              |
| until    | Repeats until cond. true                 | `say $i++ until $i >= 10`             |
| for      | Iterates over list                       | `say $_ for @list`                    |
| foreach  | Synonym for `for`                        | `doit foreach @args`                  |
| when     | Experimental; runs if smartmatch true    | `warn when /foo/`                     |

- Only **one modifier** per statement.
- **Special**: With `do { ... }`, block runs once before condition.

---

## 5. **Compound Statements (Blocks)**

- Defined by `{ ... }` (curly braces).
- **Disambiguation:**
- `{ ... }` could mean **block** or **anonymous hash**.
- Use `;` after `{` for block: `{; ... }`
- Use `+{ ... }` for hashref: `+{ ... }`

### **Control Flow Constructs**

| Structure           | Form(s)                                      |
|---------------------|----------------------------------------------|
| if / unless         | `if (EXPR) { ... }` / `unless (EXPR) { ... }`|
| if-elsif-else       | Chained                                      |
| loops               | `while`, `until`, `for`, `foreach`           |
| loop labels         | `LABEL: while (...) { ... }`                 |
| continue blocks     | `... continue { ... }`                       |
| try-catch-finally   | Requires `use feature 'try'`                 |
| defer blocks        | Requires `use feature 'defer'`               |
| switch-like         | Experimental: `given`, `when`, `default`     |

### **Block as Single-Iteration Loop**

- Bare `{ ... }` acts as a loop that runs once; can use `next`, `last`, `redo`.

---

## 6. **Loop Control**

| Statement | Effect                                                |
|-----------|------------------------------------------------------|
| next      | Skip to next iteration                               |
| last      | Exit loop                                            |
| redo      | Restart loop without evaluating condition            |
| continue  | Block runs after each iteration (before next test)   |

---

## 7. **For & Foreach Loops**

- **for (C-style):** Like C, but `my` variables are scoped to loop.
- **foreach:** Iterates over list; variable is alias to each item.
- **Multiple values per iteration:** Since Perl 5.36: `for my ($k, $v) (%hash) { ... }`

| Syntax Example                | Description                                  |
|-------------------------------|----------------------------------------------|
| `for (@array) { ... }`        | $_ aliases each element                      |
| `for my $e (@elements) { ... }`| $e is lexically scoped                       |
| `foreach \my %h (@refs) { ... }`| Perl 5.22+, `use feature 'refaliasing'`     |
| `foreach my ($k, $v) (%hash)` | Multiple at once (Perl 5.36+)                |

---

## 8. **Try/Catch/Finally**

- Available with `use feature 'try'`.
- `try { ... } catch ($e) { ... } finally { ... }`
- `catch` sees exceptions; `finally` always runs on scope exit.

---

## 9. **defer Blocks**

- `defer { ... }`: Code runs at block exit (LIFO order).
- Requires `use feature 'defer'`.
- Cannot change outer control flow, but can throw exceptions.

---

## 10. **Switch Statements (`given`/`when`)**

- **Experimental**: `use feature 'switch'` or `use v5.10+`
- `given ($var) { when (COND) { ... } default { ... } }`
- `foreach` can also topicalize `$_`.
- **Smartmatch operator** (`~~`) used for comparison in `when`.
- **Ambiguities:** Behavior differs in various contexts and Perl versions.

---

## 11. **Goto**

| Form         | Use Case                                      |
|--------------|-----------------------------------------------|
| goto LABEL   | Jumps to labeled statement                    |
| goto EXPR    | Computed goto (dynamic label)                 |
| goto &NAME   | Replaces current sub with another call        |

> **Not for structured code; use only with care.**

---

## 12. **Ellipsis (`...`)**

- Placeholder for unimplemented code.
- Throws exception if executed.
- **Syntax:** `...;` or `...` before `}`.

---

## 13. **PODs (Plain Old Documentation)**

- Start with `=head1`, end with `=cut`.
- Ignored by compiler at statement boundaries.

---

## 14. **Line Directives**

- `# line 42 "file.pl"`: Sets line/file for error messages.

---

## 15. **Feature Table**

| Feature                  | Perl Version | Status         | Enable with               |
|--------------------------|-------------|----------------|---------------------------|
| `try/catch/finally`      | 5.34+       | Experimental   | `use feature 'try'`       |
| `defer`                  | 5.36+       | Experimental   | `use feature 'defer'`     |
| `switch/given/when`      | 5.10+       | Experimental   | `use feature 'switch'`    |
| foreach refaliasing      | 5.22+       | Experimental   | `use feature 'refaliasing'`|

---

## 16. **Ambiguities and Gotchas**

- `{ ... }` can be block or hashref; disambiguate with `;` or `+`.
- Statement modifiers: Only one allowed; not for variable declarations.
- Loop control (`next`, `last`, `redo`) only valid in loops or bare blocks.
- `given/when` behavior is version- and context-dependent.
- Ellipsis ("...") is only legal as a stand-alone statement.
- Line directives: Avoid line number collisions for debuggers/profilers.

---

## 17. **Code Examples**

```perl
# Statement modifiers
print "big\n" if $x > 10;

# Compound statement
if ($x > 10) { print "big\n" } else { print "small\n" }

# For loop (C-style)
for (my $i = 0; $i < 5; $i++) { print "$i\n" }

# foreach loop
for my $item (@array) { ... }

# try/catch
use feature 'try';
try { die "fail" } catch ($e) { warn $e }

# defer
use feature 'defer';
{
defer { say "scope exit" }
}

# switch (given/when)
use v5.10;
given ($color) {
when ("red") { say "stop" }
when ("green") { say "go" }
default { say "wait" }
}
```

---

## 18. **Compare: Perl vs. Python Blocks**

| Language | Block Delimiting | Whitespace-significant? | Block as Expression? |
|----------|------------------|------------------------|----------------------|
| Perl     | Curly braces     | No                     | Yes (do { ... })     |
| Python   | Indentation      | Yes                    | No                   |

---

## 19. **How to Run/Experiment**

1. Save code to `test.pl`
2. Run with:
```sh
perl test.pl
```
3. To test experimental features, add e.g. `use feature 'try';` at the top.

---

> For comprehensive details, always consult `perldoc perlsyn` and related docs (`perldata`, `perlsub`, `perlmod`, `perlpod`).
