# Machina specification reference

## Project manifest (.mvm)

```
project {
    machine = "machine.mstate";
    grammar = "syntax.mgram";
    lowering = "compile.mlower";
    baseline_after = 100;
    optimize_after = 1000;
    quantum = 64;
}
```

All paths are resolved relative to the manifest. Thresholds count executed VM
instructions, not source lines or native instructions. The quantum must be
positive; baseline_after <= optimize_after. Equal thresholds skip one tier.

## Grammar (.mgram)

A grammar is token-oriented, with ordered PEG alternatives. A named production
produces an AST node bearing its production name. Literal tokens and the `.` wildcard
are consumed but not captured. INT, IDENT and STRING are captured as leaf nodes;
EOF consumes no input. The first production is the default entry, or use
`start Rule;`. A production can also be named `start` using `start = …;`.

```
start Program;
Program = Expr EOF;
Expr = Atom Tail*;
Tail = "+" Atom;
Atom = Integer | "(" Expr ")";
Integer = INT;
```

| Construct | Meaning |
|---|---|
| `A B` | Sequence |
| `A / B` or `A | B` | Ordered choice |
| `A*` | Repetition, zero or more |
| `A+` | Repetition, one or more |
| `A?` | Optional |
| `(A B)` | Group |
| `"text"` | Literal lexical token |
| `.` | Any one token other than EOF, including quoted strings |
| `INT` | Decimal or hexadecimal token |
| `IDENT` | ASCII-style identifier |
| `STRING` | Quoted string token |
| `EOF` | End of file |

The shared lexer skips whitespace and # or // line comments; it has fixed token
categories rather than user-defined regex lexical rules. Quoted strings support
escaped characters, including newline and tab. Punctuation includes compound
operators ->, ==, !=, <=, >=, &&, ||, <<, >>, :=. Operators without spaces are
lexed as individual tokens when not listed above.

The wildcard matches one lexer token, not one character: for example, `.` can
consume the full token `>=`. Use `"."` to match a literal period.

Numeric tokens are validated when lowered or parsed as a specification constant.
Parsing must consume the entire input. Undefined productions, left recursion,
nullable repetitions, excessive recursive depth and parse work exhaustion are
diagnosed. PEG choices are committed locally; they are not generalized CFG
ambiguity resolution.

## Machine (.mstate)

```
machine Example {
    stack = 1024;
    slots = 64;
    memory = 1024;
    fuel = 100000;

    instruction PUSH(n:i64) stack 0 -> 1 {
        push(n);
        next;
    }
    instruction ADD() stack 2 -> 1 {
        let rhs = pop();
        let lhs = pop();
        push(lhs + rhs);
        next;
    }
    instruction JZ(dst:target) stack 1 -> 0 {
        if (pop() == 0) { jump(dst); } else { next; }
    }
    instruction HALT() stack 1 -> 0 {
        halt(pop());
    }
}
```

State consists of a PC, a bounded word stack, fixed-size named-by-lowering slots,
bounded memory cells, result, execution status, error and step counter. The
storage banks contain 64-bit words. Stack capacity can be zero for register
machines. Slots and memory are zero-initialized. Programs start at PC zero with
an empty stack; uninitialized source-level slots read as zero unless the
specified language adds explicit initialization policy.

Operand categories are i64 (alias imm), target (an absolute instruction index)
and slot (a slot index). Every operand is an unsigned 64-bit bit pattern; i64
arithmetic wraps modulo 2^64. Comparisons, division and remainder use signed
two's-complement interpretation. Right shift is arithmetic, left shift
wraps, and shift counts are masked to 0..63. INT64_MIN / -1 wraps to INT64_MIN,
and the corresponding remainder is zero. Division by zero traps. Boolean
values are zero or one; all nonzero inputs are true.

### Expression forms

- Integer constants, true, false, operand references, immutable lexical locals.
  `true` and `false` are reserved and cannot name operands or locals.
- Unary operators: -, !, ~.
- Binary operators in increasing precedence: ||, &&, |, ^, &, == !=,
  < <= > >=, << >>, + -, * / %. Binary operators associate left.
- pop(), peek(), load(slot), read(address), pc(), depth(), steps().

Evaluation is left-to-right, including operands of && and ||. These logical
operators are deliberately eager; use a conditional statement for short-circuit
effects. Builtin pop/peek perform checked stack access; load/read check bounds.

### Statements

- `let name = expression;`: bind a local within its lexical scope.
- `push(expression);`: push a word.
- `store(index, value);`: write a slot.
- `write(address, value);`: write a memory cell.
- `require(expression);`: trap if false.
- `if (expression) { ... } else { ... }`: conditional; else optional.
- `next;`: PC += 1 and terminate this transition.
- `jump(target_operand);`: set PC and terminate this transition.
- `halt(expression);`: store result, set Halted and terminate.
- `trap;`: set explicit trap status and terminate.

Each nontrapping terminal path must realize the declared stack effect, and
every path must terminate. The validator tracks minimum required stack depth
and maximum relative stack peak; rejoins must have identical relative depth.
An explicit trap need not realize the final declared stack effect, but cannot
access below its declared input depth. Conditional branches can have distinct
targets. A jump must refer directly to a typed target operand (not an expression)
so that control flow can be soundly verified. Results and state changes before
a trap are preserved; traps do not roll back instructions.

Starting an instruction checks its declared input depth and net output
capacity. A VM step consumes one unit of fuel before its transition executes.
The steps() builtin observes that incremented counter. A zero budget yields
without executing. Yielded execution can resume in any tier.

## AST lowering (.mlower)

```
lower Program { child 0; emit HALT(); }
lower Expr { all; }
lower Tail { child 0; emit ADD(); }
lower Atom { child 0; }
lower Integer { emit PUSH(value(0)); }
```

- `child N;`: recursively lower the Nth child (0-indexed).
- `rest N;`: recursively lower children N through the end.
- `all;`: lower every child in order.
- `emit OPCODE(args...);`: append an explicit bytecode instruction.
- `value(N)`: get the INT child and convert to a 64-bit immediate.
- `slot(N)`: intern the IDENT child as a numbered slot.
- `label(name)`: use a scoped label's absolute instruction address.
- `with name { ... }`: create a lexical label scope for forward/backward jumps.
- `mark name;`: bind label at current bytecode position.
- Immediate numbers (including negative literals) are accepted for i64 operands.

For example, the loop rule in the while example lowers its first child (condition)
and then its remaining body children:

```
lower Loop {
    with top {
        with done {
            mark top;
            child 0;
            emit JZ(label(done));
            rest 1;
            emit JMP(label(top));
            mark done;
        }
    }
}
```

Each label must be marked once inside its scope; different recursively lowered
AST nodes receive independent labels. Child references are checked against the
matching node at compile time. The compiler does not infer a source-level type
system, lexical binding scope or missing lowering rules.

## Bytecode

Text assembly contains one instruction per line, optional labels and decimal or
hexadecimal operands. Target operands accept labels or unsigned absolute PCs.
Slot operands accept unsigned indices or names declared by `.slot name` or
`.slot "quoted name"`; declarations can follow their uses. Numeric slots are
checked against machine capacity. Defined slot names are capped at 4,096 bytes
in both text and binary bytecode. The disassembler preserves slot metadata
and emits round-trippable assembly.

Binary files use magic MACHBC01, an eight-byte machine fingerprint, slot count,
instruction count, length-prefixed slot names, and opcode/operand records.
Each numeric field is unsigned little-endian 64-bit. The machine fingerprint
is FNV-1a over the canonical semantic structure. It detects accidental
incompatibility, not hostile tampering. All files are verified on loading.
Malformed, truncated, out-of-range and trailing data are diagnosed.

## Status and trap codes

Running, Halted, Trapped, Yielded. Trap codes are None, StackUnderflow,
StackOverflow, Bounds, DivideByZero, Requirement, ExplicitTrap, BadPC,
BadEffect, Internal. Host diagnostics (file/parser/compiler errors) are
separate from VM traps.

CLI return codes: 0 success/halt, 1 VM trap, 2 host diagnostic or usage,
3 budget exhaustion; differential testing returns success for matching
outcomes even when all tiers trap or yield.
