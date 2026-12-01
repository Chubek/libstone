# Frontend status: lexer and source model

Owner: Grace (task-1). This note is normative for what the lexical half of
completion phase 2 actually implements. Anything not listed as complete is
*not* implemented and must be treated as unsupported rather than assumed.

## Complete and tested (`tests/lexer_test.cpp`)

- **Token inventory.** The full `TokenKind` list frozen in
  `docs/CONTRACT.md`: `end name number string`, the 22 Lua 5.4 keywords
  (`and break do else elseif end false for function goto if in local nil not or
  repeat return then true until while`), and every operator:
  `+ - * / // % ^ # & ~ | << >> == ~= <= >= < > =`
  plus `( ) { } [ ] ; : :: , . .. ...`.
  `ccamr::to_string(TokenKind)` gives the canonical spelling.
  The inventory is final; new enumerators are append-only and must be
  announced to the parser owner (Donald).
- **Comments.** `--` short comments, `--[[...]]` and `--[==[...]==]` long
  comments at every level, including the first-newline skip rule. `--[x` and
  `--[=x` are correctly *short* comments because they are not long-bracket
  openers (Lua's rule). Comments never appear in the token stream.
- **Whitespace/newlines.** Space, horizontal tab, `\n`, `\r`, `\v`, `\f`.
  LF, CR, CRLF and LFCR each count as exactly one line break (Lua's
  `inclinenumber` pairing), so line/column spans match the reference.
- **Long strings.** `[[...]]`, `[=[...]=]`, ... up to
  `Limits::long_bracket_level`. The first newline directly after the opening
  bracket is skipped; interior line breaks are *normalised to `\n`* (exactly
  what Lua 5.4 saves); a mismatched closing level is unterminated.
- **Short strings.** Both quote styles, all Lua 5.4 escapes:
  `\a \b \f \n \r \t \v \\ \" \'`, escaped line breaks (LF, CRLF, CR decode to
  one `\n`), `\z` (skip following whitespace), `\xXX` (exactly two hex
  digits), `\ddd` (up to three decimal digits, value <= 255), and
  `\u{XXX}` (at least one hex digit, any number of leading zeros, value
  <= `0x7FFFFFFF`, encoded with Lua's extended UTF-8 writer, so
  `\u{7FFFFFFF}` is six bytes; `\u{80000000}` is a lexical error). Invalid
  escapes are lexical errors with the span of the escape.
- **Numerals.** Decimal integers and floats, decimal exponents, hexadecimal
  integers and floats (`0x1p4`, `0x.8p1`), `1.` and `1e10`. Token text is the
  raw spelling. Validity follows Lua's `read_numeral` + `luaO_str2num`:
  a numeral touching a letter (`123abc`, `0x1g`) is a *malformed number*
  spanning the whole spelling, and `1..2` is malformed (spaces are required).
  Integer-vs-float classification follows `l_str2int`: hexadecimal integers
  wrap modulo 2^64 (`0xFFFFFFFFFFFFFFFF` is `-1`,
  `0x8000000000000000` is `INT64_MIN`); decimal literals that do not fit
  `std::int64_t` are floats (`9223372036854775808`, `1e400` -> `inf`).
  `lex_numeral_is_integer` / `lex_numeral_integer` expose exactly that
  classification for the parser/number layer. They are intentionally
  self-contained so `lexer.hpp` compiles alone; the canonical conversion
  helper is `ccamr::str2num` in `number.hpp` (Edsger), and its subtype rules
  must agree with these (verified against `lua5.4` before `number.hpp`
  landed). The lexer keeps its own *validation* so malformed numerals are
  lexical errors even if `number.hpp` is not included.
- **Shebang.** A leading `#!` line is skipped, including its line break
  (`luaL_loadfilex` behaviour for executable scripts). A bare leading `#`
  is still the length operator, so `#t` is lexed as `# t`.
- **Spans.** Every token carries byte `offset` plus 1-based `line`/`column`
  for both ends; the final `end` token is an empty span at end of input.
  Comments and whitespace are not tokens, but token offsets remain absolute
  and contiguous with the raw source.
- **Bounds.** Enforced from `Limits`: `source_bytes` (input size), `tokens`
  (token count), `string_bytes` (decoded bytes of one string literal),
  `comment_bytes` (raw bytes of one comment), `long_bracket_level` (number of
  `=` in a long bracket). Overruns throw `ccamr::Error` with
  `ErrorCategory::limit`; malformed input throws `ErrorCategory::lexical`.
  Every error carries the exact span of the offending construct.
- **Source model** (`source.hpp`). `SourceFile` owns a name plus bytes and
  provides a line index, `position_at(offset)`, `span(begin, end)`, exact
  `line(n)` / `line_of(offset)` extraction and a caret diagnostic renderer
  (`render(span, message[, label])`, `render(Error)`). Rendering a
  multi-line span marks the first line and reports the end position.
- **Diagnostics** (`diagnostic.hpp`, additive). `ErrorCategory`
  (`lexical syntax runtime limit internal`), `TraceEntry` call traces, and
  `Error::category()/source_name()/trace()/add_trace()/with_source_name()`.
  The original two-argument `Error(Span, std::string)` constructor and every
  pre-existing field keep working (default category `runtime`).

## Not implemented / deliberately out of scope here

- **Identifiers are ASCII-only.** Lua's default C locale is ASCII, but bytes
  >= 0x80 in identifiers are rejected as `unexpected symbol` rather than
  locale- or UTF-8-aware lexing. A UTF-8 identifier error is explicit, never
  silently skipped.
- **No NUL-in-source policy beyond escapes.** Raw `0x00` bytes in a source
  buffer are not rejected by the lexer; Lua itself cannot receive them
  through a C string. Escaped `\0` inside strings is fully supported.
- **No parser work.** Grammar, statements, expression precedence, attributes
  (`<const>`, `<close>`), labels/goto restrictions and scope resolution belong
  to `parser.hpp`/`ast.hpp` (Donald). The lexer only supplies tokens.
- **No `number.hpp` conversion helpers.** Numeral *classification* is here;
  exact decimal/hex float value production and `tonumber`/`tointeger`
  semantics are Edsger's `number.hpp`.
- **No source-map/`debug` integration.** `SourceFile` is not yet registered in
  any state, and no chunk-name stack or `debug.getinfo` metadata is built.
- **No incremental/streaming lexer.** `lex` takes the whole chunk in memory,
  bounded by `Limits::source_bytes`.
- **Spans on errors thrown by other owners** may still default to
  `ErrorCategory::runtime`; only lexer/source diagnostics set categories.

## Compatibility notes verified against `lua5.4` (5.4.9, `/usr/bin/lua`)

A 49-case literal corpus (`tests`-style driver kept out of tree) was compared
with `load("return " .. literal)`: acceptance/rejection agreed on every case,
including `0x.8p1`, `1.`, `.5`, `1e400`, `0xFFFFFFFFFFFFFFFF`,
`9223372036854775808`, `\u{7FFFFFFF}`, `\300`, `\x1`, `--[x`, `[=[a]]b]=]`
and the malformed-number group. Long-bracket newline normalisation and the
first-newline skip rule were checked against the same interpreter. That driver
is not committed, so the run is a historical snapshot; `tests/lexer_test.cpp`
and the corpus cases are the checks that run here.

## Known interaction with the scaffold's legacy subset

The scaffold's legacy assertions are gone: `tests/tests.cpp` is now the positive
smoke suite registered as `ccamr_tests`, it exercises the documented top-level
API rather than asserting that unimplemented features fail, and it passes.
`tests/lexer_test.cpp` covers long comments directly.
