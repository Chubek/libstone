# Named lexical providers

The additive SH_LEXER hook allows a language parser to consume a separately
registered lexer. It receives the prepared source, and returns a bounded
text protocol beginning with `SHIBA30-LEX/1\n`, followed by
`kind TAB begin TAB end LF` records. The engine verifies every token's
ordering, bounds and spelling of its kind, and derives text from source
itself. There is no way for a lexer to fabricate token text independently
of its span. The visitor is called only after the entire result is valid.

`<shiba30/frontend_lexer.hpp>` offers a real Firestone LibLR longest-match
DFA provider (bounded DFA construction, literal and regex rules, skipping).
A custom parser can invoke `tokenize_with(ctx, "default")` and construct
language-specific AST nodes. The token-only reference parser is designed
for lexical tools, not arbitrary grammar syntax. Scannerless providers
e.g. Tria own their lexical convention and do not consume this token
stream unless an explicit adapter does so.

Example manifest:

```yaml
language: Tokens
extends: ShibaCore
syntax:
  lexer:
    - kind: integer
      pattern: '[0-9]+'
    - kind: plus
      pattern: '+'
      literal: true
    - kind: whitespace
      pattern: '[ ]+'
      skip: true
  parser: tokens
semantic: false
```

The lexer object must live through the native context; profile-scoped
callback ownership handles that automatically. Patterns and providers
are trusted definitions, with bounded DFA states and result counts.
