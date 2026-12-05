# Parser and AST (`include/ccamr/ast.hpp`, `include/ccamr/parser.hpp`)

Owner: Donald (parser/AST). Status: the **syntax half of completion phase 2** is
implemented: the full Lua 5.4 grammar is parsed into an owned, span-annotated
tree, and Lua's `goto`/label/`break` rules are checked by a separate pass. Name
resolution, `_ENV`, constant folding, `<const>`/`<close>` enforcement and
multi-return *adjustment* are deliberately **not** done here; they belong to the
IR/semantic layer (`ir.hpp`, `bytecode.hpp`) and the runtime.

## Build and test

```sh
g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror \
    tests/parser_test.cpp -o /tmp/parser_test && /tmp/parser_test
```

Current output: `parser tests passed`. The header also compiles alone
(`g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror -c` on a translation
unit that includes only `ccamr/parser.hpp`).

## Public API

```cpp
Chunk parse(std::string_view source, Limits limits = {});   // frozen name
Chunk parse(const SourceFile& file, Limits limits = {});    // additive: names errors
LabelCheck validate_labels(const Chunk& chunk);             // structured pass
void check_labels(const Chunk& chunk);                      // throwing form
std::string dump_ast(const Chunk&);   / dump_ast(const Block&)
std::string dump_expr(const Expr&);   / dump_stmt(const Stmt&)
```

`parse` is purely syntactic and stateless: it never consults the standard
library, never resolves a name, and keeps no global data. Errors are
`ccamr::Error` with `ErrorCategory::syntax` (grammar, labels) or
`ErrorCategory::limit` (bounds); lexical failures keep `ErrorCategory::lexical`
from `lexer.hpp`. A returned `Chunk` owns every string, span and child node, so
it may outlive the source buffer (verified by a test).

## Grammar implemented

The whole Lua 5.4 grammar (`lparser.c`), including:

```
chunk      ::= block
block      ::= {stat} [retstat]
stat       ::= ';' | varlist '=' explist | functioncall | label | break
             | goto Name | do block end | while exp do block end
             | repeat block until exp
             | if exp then block {elseif exp then block} [else block] end
             | for Name '=' exp ',' exp [',' exp] do block end
             | for namelist in explist do block end
             | function funcname funcbody | local function Name funcbody
             | local attnamelist ['=' explist]
attnamelist::= Name attrib {',' Name attrib}
attrib     ::= ['<' Name '>']                    -- 'const' or 'close' only
retstat    ::= return [explist] [';']
funcname   ::= Name {'.' Name} [':' Name]
funcbody   ::= '(' [parlist] ')' block end
parlist    ::= namelist [',' '...'] | '...'
exp        ::= nil | false | true | Numeral | LiteralString | '...'
             | functiondef | prefixexp | tableconstructor | exp binop exp
             | unop exp
prefixexp  ::= var | functioncall | '(' exp ')'
var        ::= Name | prefixexp '[' exp ']' | prefixexp '.' Name
functioncall ::= prefixexp args | prefixexp ':' Name args
args       ::= '(' [explist] ')' | tableconstructor | LiteralString
tableconstructor ::= '{' [fieldlist] '}'
fieldlist  ::= field {fieldsep field} [fieldsep]
field      ::= '[' exp ']' '=' exp | Name '=' exp | exp
```

Operator priorities are copied from Lua 5.4's `priority` table, so
`1+2*3`, `2^-3`, `-2^2`, `2^3^4`, `a..b..c`, `x//y%z`, `1<<2+3`,
`a<b==c`, `not a == b`, `a and b or c` all group exactly as upstream. Unary
priority is 12, `^` is `{14,13}` and `..` is `{9,8}` (both right-associative).

CCAMR also parses [gradual type annotations](typing.md) and the `->` expression
operator. `parse` does not run the optional type checker.

Other implemented rules worth naming:

- **Multiple targets**: `a, b, t.x, t[1] = ...` parses; targets are restricted
  to `Name`/`Index` nodes, so `(a) = 1` and `f() = 1` are rejected with Lua's
  `syntax error near '='`.
- **`local` attributes**: `<const>` and `<close>` are recorded on each name with
  their spans; an unknown attribute is `unknown attribute 'x'`, and two
  `<close>` names in one list is `multiple to-be-closed variables in local
  list`. Lua 5.4.9 accepts `<close>` in a non-final position (`local x <close>,
  y = 1, 2`), and so does this parser — verified against `/usr/bin/lua`.
- **Function declarations**: global (`function f`), dotted (`function a.b.c`),
  method (`function a.b:m`, recorded as `has_method`, body has an implicit
  `self`), local (`local function f`) and anonymous (`function ... end`).
- **Suffix chains**: `a.b[1]:m(x).c(n)` builds nested `Index`/`Call`/
  `MethodCall` nodes; `f"str"` and `f{1}` are single-argument calls, as in Lua.
- **Table constructors**: array, `name = value` and `[key] = value` fields,
  `,`/`;` separators, optional trailing separator, `{,}` rejected. Last-field
  multi-return is representable (an array field whose value is a call/vararg).
- **`return`** must be the last statement of its block (only one optional `;`
  after it, exactly like `retstat`); `return 1;;` reports
  `'<eof>' expected near ';'`.
- **Empty statements**: each `;` becomes an `EmptyStmt`, so `;;;` yields three
  nodes.
- **Varargs**: `...` outside a vararg function is
  `cannot use '...' outside a vararg function`; the main chunk is variadic.

## AST layout (also `ast.hpp`'s documentation)

All nodes are owned: `std::unique_ptr`, `std::vector`, `std::string`,
`std::variant`. There are no raw pointers, no views into the token vector and no
`union`s.

```cpp
struct Chunk   { Block body; Span span; };
struct Block   { Span span; std::vector<StmtPtr> statements; };
struct Stmt    { Span span; std::variant<EmptyStmt, LocalStmt, AssignStmt,
                 CallStmt, DoStmt, WhileStmt, RepeatStmt, IfStmt,
                 NumericForStmt, GenericForStmt, FunctionDeclStmt,
                 LocalFunctionStmt, GotoStmt, LabelStmt, BreakStmt,
                 ReturnStmt> node; StmtKind kind(); template<class T> T* get(); };
struct Expr    { Span span; std::variant<NilLit, BoolLit, IntLit, FloatLit,
                 StringLit, NameExpr, VarargExpr, UnaryExpr, BinaryExpr,
                 IndexExpr, CallExpr, MethodCallExpr, FunctionExpr, TableExpr,
                 ParenExpr> node; ExprKind kind(); template<class T> T* get(); };
struct Function{ Span span; bool method; std::vector<Param> params;
                 bool vararg; Span params_span; Block body; };
```

`ExprKind`/`StmtKind` are the variant indices (`static_assert`ed), so
`expr.kind() == ExprKind::binary` and `expr.get<BinaryExpr>()` always agree.
Operators are stored as the frozen `TokenKind` (`TokenKind::kw_and`,
`TokenKind::plus`, ...). Literal integers/floats keep their source spelling in
`IntLit::raw`/`FloatLit::raw` next to the converted value from `number.hpp`;
strings hold decoded bytes. `ParenExpr` exists so the IR can distinguish
`(f())` (one value) from `f()` (all values). Multi-return is otherwise
*represented*, never applied: the last element of an expression list keeps its
`Call`/`Vararg` form.

## Dumper (for tests and for the IR owner)

`dump_expr` prints a compact one-line S-expression, `dump_ast` an indented tree.
Both are deterministic, locale-free and independent of the source text:

```
parse("return 1+2*3")            -> dump_expr -> "(+ 1 (* 2 3))"
parse("local a, b <const> = 1, 2") -> dump_ast ->
block
  local a, b<const>
    value 1
    value 2
```

`dump_ast` heads: `local`, `assign` (with `target`/`value` children), `call`,
`do`, `while <cond>`, `repeat`/`until <cond>`, `if` (`branch`/`elseif`/`else`),
`for-num <var>`, `for-in <names>`, `function-decl <path>[:<method>]`,
`local-function <name>`, `goto`, `label`, `break`, `return`, `empty`, `params`,
`block`. Function bodies dump as `params (self a b ...)` followed by a `block`.

## Directives

CCAMR adds one non-Lua lexical form: `{!` opens a directive annotation. The
lexer emits `TokenKind::directive_open` (a token kind appended after the frozen
Lua inventory, so every Lua token keeps its number and meaning), and the parser
consumes the directive and removes it from the token stream. Directives are
never statements, expressions or runtime values.

```
directive := '{!' Name [ '#' Name ] [ ':' (String | '(' [ Name { ',' Name } ] ')') ] '}'
```

Whitespace and comments are skipped by the lexer. Parenthesized parameters are
identifiers, as in `{!Name#target:(params)}`. A Lua string literal can be used
instead, as in `{!sink:"foobar.i"}`. Directives cannot nest.

Each directive is recorded in `Chunk::directives` in source order as a
`ccamr::Directive{name, target, params, span, statement_span, has_statement, value}`.
`value` contains the decoded string if the directive used a string literal.
`span` is the directive's own extent; `statement_span`/`has_statement` record
the nearest statement that contains the directive or immediately follows it, so
the `meta` macro layer has a stable source region to inspect or rewrite.

Lookup helpers are shared by the parser, serializer and `meta` layer:
`find_directive`, `find_directives` (by name/target or by target alone) and
`directives_for_statement`, each with a `Chunk` overload. Directives are
serialized in every format and in both semantic and non-semantic modes; they
are non-executable, so `emit_source` re-emits them as annotations and they do not
affect the resulting Lua program.

## Diagnostics

Formats follow upstream byte for byte: `unexpected symbol near 'X'`,
`'<token>' expected near 'Y'`, `syntax error near '='`, plus the label messages
below. Quoting matches Lua's `luaX_token2str`: symbols, keywords, names and
numerals are single-quoted, while `<eof>`, `<name>`, `<string>` and `<number>`
appear bare in `... expected` and `<eof>` appears bare after `near` (upstream
prints `unexpected symbol near <eof>` and `<eof> expected near ';'`).
Every `Error` carries the byte/line/column `Span` of the offending token;
`parse(const SourceFile&, ...)` additionally sets `source_name()` so
`SourceFile::render` can draw a caret line. Compared against Lua 5.4.9
(`/usr/bin/lua`) on a 112-case accept/reject matrix plus a 21-case message
matrix: identical acceptance and identical text on every case, except that a
`near` position holding a *string* token shows its decoded bytes rather than
its raw spelling, and except the const check described under gaps.

## `goto`, labels and `break` (`validate_labels`)

`validate_labels` walks every function body (including anonymous functions
inside expressions, table constructors and call arguments) and returns
`LabelIssue{span, message, label}` records in a deterministic order
(label/break issues in source order, then unresolved gotos per function); `parse` runs `check_labels` and
throws the first issue, so syntax and label errors surface at parse time like
upstream. Implemented rules:

- A label is visible in the block where it is defined and in nested blocks.
  Labels do not cross function boundaries.
- Duplicate label in one block: `label 'l' already defined on line N`.
- A `goto` with no visible label: `no visible label 'x' for <goto> at line N`.
- A jump that would enter the scope of a local:
  `<goto l> at line N jumps into the scope of 'x'`.
- Lua's "label at end of block" rule: a label followed only by empty statements
  and other labels is treated as already outside the block's locals, so
  `goto l local x ::l::` is legal (verified against 5.4.9).
- `break` outside a loop: `break outside loop near 'break'`, including inside a
  function nested in a loop (loops do not cross function boundaries).

## Limits

Same `Limits` object as the lexer; no new fields were added.

| Limit | Use |
| --- | --- |
| `source_bytes` | enforced by `lex` |
| `tokens` | enforced by `lex`; also a defensive bound on AST node count |
| `nesting` | parser recursion depth (expressions, statements, blocks, functions) |
| `locals` | local declarations per chunk, including parameters and loop variables |

`tests/parser_test.cpp` exercises all four with real limit-category errors.

## Known gaps (explicit)

- **`<const>` is enforced after parsing, not by the parser.** `local x <const>
  = 1; x = 2` parses; the compiler rejects it with Lua's message
  (`attempt to assign to const variable 'x'`). The check belongs to the
  IR/resolver, which has the declaration information in `LocalDecl::attr`.
  Runtime `<close>` behaviour is the VM's.
- **No "to-be-closed must be last" rule**, because Lua 5.4.9 itself accepts
  `local x <close>, y = 1, 2` (verified). Only the multiple-`<close>` rule is
  enforced. Runtime closing behaviour is the VM's.
- **`goto` targets are not numbering labels**, no line/PC mapping beyond spans;
  the IR layer must assign label addresses.
- **No parser-side `break` desugaring**: `BreakStmt` stays a node; the IR decides
  how to encode it.
- **No constant folding, no name resolution, no `_ENV`, no implicit `self`
  insertion** (only `Function::method`), no multi-return adjustment.
- **No source text retention and no incremental parsing.** Spans are the only
  source link. AST serialization and round-trip live in a separate header,
  `ast_sexpr.hpp` (S-expression/JSON/YAML/BSON, with `emit_source` recovering
  runnable Lua); see [`docs/meta.md`](meta.md).
- **String tokens in `near` positions** show decoded bytes
  (`near '"b"'`) instead of the raw spelling with escapes, because the frozen
  `Token` does not keep raw text for strings.
- **`tests/tests.cpp` is a positive smoke suite** over the documented top-level
  API; it no longer asserts that unimplemented features are rejected, and
  nothing in the tree reads the scaffold's removed `Chunk::statements` field.
