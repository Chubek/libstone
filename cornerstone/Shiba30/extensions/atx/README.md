# ATX: compositional syntax extensions for the built-in C23 parser

ATX rules use the existing `sh_atx_register`/SDK `rule` interface and LibLR
LALR parsing tables. A rule has an anchor slot (primary, statement,
or declaration), immutable EBNF, optional reserved keyword,
priority, and token budget. No code generation is involved.

New quoted terminal classes compose the existing C parser into a rule:

| Terminal | Native subtree |
|---|---|
| `@expression` | Assignment expression (precedence excludes bare comma) |
| `@statement` | Scoped statement, including a compound block |
| `@declaration` | Native declaration |
| `@type` | Native type-name |

For example:

```ebnf
Unless = 'unless' '(' '@expression' ')' '@statement';
```

Register for `SH_STATEMENT` with label `unless`, keyword `unless`.
The resulting AST node children are the literal token `unless`, literal `(`,
real expression subtree, literal `)`, and real statement subtree. A PPX
node handler can lower this node to a C `if` with a negated condition; see
`../ppx/example.cpp`. Native expression precedence and nested ATX rules still
apply inside an embedded subtree. CST retains the original extension spelling.

An embedded parser must consume input after a lexical prefix. Left-recursive
rules beginning with an embedded parser are rejected at registration, even if
that prefix is optional. Literal/category shifts win over embedded classes;
when more than one class is legal, expression, statement, declaration, then
type are attempted in order. Each native subtree is greedy up to its natural
boundary: use unambiguous delimiters and do not rely on arbitrary global
backtracking. Rule recognition prefers the longest accepted prefix, then
priority, then registration order. Unsuccessful speculative matches restore
cursor, AST, declarations, scopes and extension bookkeeping; diagnostics from
such probes are suppressed. Token, recursion and composition-work limits stop
unbounded probes. The original lexical-only ATX mode is unchanged.

This adapter extends the built-in **C23** syntax, not every custom dialect.
A profile-specific parser can implement its own grammar extensions and emit
AST nodes for the language-neutral PPX engine. The author of a composition
rule is responsible for scope/semantic intent; a captured declaration parsed
successfully may introduce C bindings, just as a normal declaration does.
