# 05 — Surface language and elaboration

Henpecked files use the proposed .hen suffix. The syntax is original and deliberately close to the style used elsewhere in Libstone.

```text
theory Arithmetic : HOL {
    import std::nat;
    def twice(n : Nat) : Nat = n + n;
    theorem twice_zero : twice(0) = 0
    proof { unfold twice; simp; }
}
```

## EBNF (initial subset)

```ebnf
file       = { theory } ;
theory     = "theory" path ":" path "{" { decl } "}" ;
decl       = import | sort | constant | definition | axiom | theorem ;
import     = "import" path ";" ;
sort       = "type" identifier ";" ;
constant   = "const" identifier ":" type ";" ;
definition = "def" identifier { binder } ":" type "=" expr ";" ;
axiom      = "axiom" identifier ":" expr ";" ;
theorem    = "theorem" identifier ":" expr proof ;
proof      = "proof" "{" { command } "}" ;
command    = identifier { argument } ";" | induction ;
induction  = "induction" identifier "{" { case } "}" ;
case       = "case" identifier [ "(" idlist ")" ] "=>" proofblock ;
proofblock = "{" { command } "}" ;
binder     = "(" identifier ":" type ")" ;
type       = atomtype [ "->" type ] ;
atomtype   = path | "(" type ")" ;
expr       = quantifier | lambda | implication ;
quantifier = ("forall"|"exists") identifier ":" type "," expr ;
lambda     = "fun" binder "=>" expr ;
implication = disjunction [ "->" expr ] ;
disjunction = conjunction { "or" conjunction } ;
conjunction = equality { "and" equality } ;
equality    = addition [ "=" addition ] ;
addition    = product { ("+"|"-") product } ;
product     = application { ("*"|"/") application } ;
application = atom { "(" [ expr { "," expr } ] ")" } ;
atom        = path | numeral | "(" expr ")" ;
path        = identifier { "::" identifier } ;
idlist      = identifier { "," identifier } ;
argument    = path | numeral | "(" expr ")" ;
```

Grammar omits advanced notation, pattern matching, local tactic syntax and comments. Define Unicode aliases in lexer and canonicalize only known glyphs; detect visually confusing symbol names without conflating distinct names. Track byte spans and diagnostics.

## Elaboration pipeline
1. Collect and check imports and theory IDs.
2. Resolve qualified symbols and lexical variables.
3. Insert implicit arguments and instantiate type schemes.
4. Typecheck bidirectionally and collect constraints.
5. Apply unification; report ambiguity, unresolved holes and unsupported overloads.
6. Build goal context from theorem statement.
7. Invoke tactics; record candidate proof DAG.
8. Lower to explicit kernel terms and replay before theorem admission.

Parser errors never authorize partial theorem state. Draft theorem holes stay in the editor and cannot be exported as a checked proof.

### Lab
Implement a Pratt expression parser plus declaration grammar. Show exact precedence for A -> B -> A and x + y * z. Build tests for reserved words, malformed delimiters, ambiguous names, recursive import cycles, and unsupported logical dialects.
