# Aurocks: design and executable contract

Aurocks is a scannerless GLR parser generator written in portable C11. It
reads a context-free grammar, builds an LR(0) automaton with SLR(1)
lookahead, compiles every terminal regular expression to a DFA, and emits
a language-neutral m4 data file. A profile turns that data into a parser
for C, C++, Go, Free Pascal, or Python.

This document is the contract shared by the tutorial chapters. The prose
may discuss alternatives; the generated artifacts follow these rules
unless a chapter explicitly labels a variant.

## Pipeline

```
grammar.g --aurock--> grammar.m4 --m4 + profiles/C.m4--> parser.c
```

`aurock -P C grammar.g -o parser.c` performs the whole pipeline. Without
`-P`, the output is the m4 data file. The profile file must be read
*before* the data file because it defines `AUROCK_EMIT`; the data file
ends by calling that macro.

The m4 layer carries only integer lists and integer byte values. It does
not contain target-language strings, so m4 quoting cannot be broken by a
C apostrophe or a Python bracket. Profiles use `m4 -P` so builtin names
such as `eval` cannot collide with identifiers in the generated program;
our macros are spelled `AUROCK_*`, and the m4 builtins we call are
spelled `m4_define`, `m4_changequote`, and `m4_dnl`.

## Grammar source

```
%name Calc
%terminal NUM /[0-9]+/
%terminal ID  /[A-Za-z_][A-Za-z0-9_]*/
%ignore /[ \t\r\n]+/
%start expr
%%
expr : expr "+" term
     | expr "-" term
     | term
     ;
term : term "*" atom
     | term "/" atom
     | atom
     ;
atom : NUM
     | ID
     | "(" expr ")"
     ;
```

- `%name` sets the diagnostic name.
- `%terminal NAME /regex/` declares a named terminal. A quoted literal
  (`"if"`, `'+'`) is also accepted and is compiled as an exact byte
  sequence.
- `%ignore /regex/` declares layout consumed between terminals. This is
  the one scanner-like convenience. It is applied greedily at token
  boundaries; it is not part of the grammar's language.
- `%start NAME` selects the start nonterminal. The first left-hand side
  is the default.
- The section after `%%` contains rules. An empty alternative is legal.
  Inline quoted literals and `/regex/` terms are allowed on the right.
- Comments are `#` to end of line, `//` to end of line, and `/* ... */`.

There are no inline semantic actions. The generated parser calls a
rule callback with the rule number and the values of its children, and a
leaf callback with the terminal number and the matched source slice.
That keeps one grammar usable from all five profiles. A profile-specific
action syntax would make the grammar language itself target-dependent.

## Recognition semantics

Every terminal is a regular expression over bytes. At each input
position the driver records **every accepting length** of every terminal,
not only the longest one. This is what makes the parser scannerless: a
grammar can distinguish `"if"` from an identifier that starts with the
same bytes, and a grammar can use a shorter numeral even when a longer
match exists.

The LR tables are LR(0) states with SLR(1) lookahead. A reduction is
offered on `t` when `t` can follow the reduced nonterminal. That filter
is sound for recognition; it may leave conflicts that a deterministic LR
parser would reject, and the GLR driver explores every action in a
conflicted entry. The recognizer accepts exactly the strings in the
grammar's language; it may report more ambiguous trees than a canonical
LR(1) table would expose.

The driver is a graph-structured stack with hash-consed nodes. A node is
keyed by `(state, previous node, forest node, input position)`. Forest
nodes are keyed by `(rule, start, end)`. A reduction adds a child tuple
to the packed forest node; a duplicate tuple is discarded. The accept
forest's alternatives are counted with saturating 64-bit arithmetic; the
default limit is one billion trees.

The semantic value is the value of the first alternative of each packed
node. `Result.ambiguous` and `Result.trees` tell the host that other
alternatives exist. A host that needs a different policy must walk the
forest; the generated API does not silently choose a different tree.

## Error and memory behavior

A failed parse reports the furthest byte position at which any stack was
still active. It does not report a grammar-specific expected-token list.
The parser allocates its nodes, forests, alternatives, and tables for one
`parse` call and frees them before returning. Callback slices point into
the caller's input and are valid only during the callback.

C and C++ values are `long long`; Go is `int64` (`Value`); Pascal is
`Int64`; Python values are ordinary integers. A grammar has no declared
value type. A host that needs a different representation should wrap or
map the callback values, or edit the profile.

## Known limits

- The grammar is not LR(1)-canonical. SLR conflicts are retained, not
  removed by state splitting.
- Forest evaluation picks the first alternative. There is no built-in
  ambiguity resolver, precedence declaration, or associativity rule.
- The packed forest can contain cycles from nullable unit rules. The
  evaluator detects a cycle and reports a failed semantic evaluation
  rather than looping.
- The Go profile is compiled and tested when a complete Go toolchain is
  present. On this machine the distribution tools live under
  `/usr/lib/go`; the test runner sets `GOROOT` when the default points at
  an empty directory. The profile uses only the Go 1 language and the
  standard library.
- The Pascal profile emits a unit named `AurockParser`. Rename the unit
  and file if a project needs a different unit name.
- The generated C parser is not thread-safe across a shared `AurockParser`
  callback object, but each `aurock_parse` call owns its internal state.
  Callbacks must synchronize any shared user data.
