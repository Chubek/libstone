# Gradual typing

CCAMR parses optional type annotations on locals, function parameters and
returns, and numeric and generic `for` variables. Annotations are preserved in
serialized ASTs and when those ASTs are emitted back to source.

```lua
local answer: Int64 = 42
local function display(x: Int64): String
    return tostring(x)
end
local show: Int64 -> String = display
local absent: String | Nil = nil
return show(answer)
```

In annotations, intersection (`&`) binds more tightly than union (`|`), and
both bind more tightly than the right-associative function arrow (`->`). Use
parentheses to group terms, for example `(Int64 | Nil) -> String`.

## Checking source

Type checking is disabled by default. In unchecked mode, type annotations do
not change how Lua values are evaluated. The gradual checker can diagnose
statically known mismatches, including mistakes in annotated assignments,
function returns, and calls through known signatures. Dynamic values can flow
through annotated positions; the checker does not insert runtime assertions or
execute Lua callbacks.

The checker uses lexical bindings and known function signatures. Mutable
unannotated locals generally remain dynamic, as do unresolved globals, table
members and unknown call results. A return annotation describes the first Lua
result. An arrow describes one argument and the first result; intersect arrows
to describe overloads.

Run the development CLI with `--check-type` to check before executing a chunk:

```sh
ccamr_cli --check-type example.lua
ccamr_cli --check-type --ppx ./rewrite example.lua
```

For PPX execution the checker sees the rewritten source. In AST output modes
(`--emit`, `--output`, `--output-mmap`, `--directives`) `--check-type` checks
the source being displayed and the chunk does not execute.

The C++ embedding flag is `ccamr::StateOptions::check_types`:

```cpp
#include <ccamr/ccamr.hpp>

ccamr::StateOptions options;
options.check_types = true;
ccamr::Engine engine(options);
const auto result = engine.eval("local answer: Int64 = 42; return answer");
```

This flag also applies to the C++ `run` and `run_retained` state overloads and to
text compiled by the VM loaders (`load`, `loadfile`, `dofile`, source `require`,
`meta.run_sexpr`, and Lua modules loaded with `meta.load_library`). `meta.parse`,
`meta.load_sexpr`, and `ppx.rewrite` can still inspect or transform unchecked
syntax. Binary chunks and precompiled IR or bytecode have no source
annotations; their existing verification still applies. The C ABI options
are unchanged and do not provide a checking flag.

Without a state, use `ccamr::typing::check(chunk, limits)` to check a parsed
chunk or `ccamr::compile_checked(source_or_chunk, limits)` to check and compile
it. These C++ entry points throw `ccamr::Error` with a source span; the
embedding facade reports a failed type check as `Status::compile_error`.

`Any` is compatible with every type in gradual checking. In strict subtyping,
`Unknown` is the top type, `Never` is the bottom type, and `Int64 | Float64`
is `Number`. Function arrows are contravariant in their domain and covariant
in their range. Custom type names are nominal and case-sensitive.

## Lua type terms

The `typing` library constructs type terms for use at runtime. These are
immutable userdata in the running VM, separate from the annotations in source.

| API | Result |
| --- | --- |
| `typing.NewTerm(name [, callback])` | Register a named term. Retrieve an existing term by omitting the callback; only a new custom name can be registered with a callback. |
| `typing.lookup(name)` | Return a registered or built-in term, or `nil` for an unregistered custom name. |
| `typing.join(a, b)`, `a \| b` | Create the union term. |
| `typing.meet(a, b)`, `a & b` | Create the intersection term. |
| `typing.arrow(a, b)`, `a -> b` | Create the function term with domain `a` and range `b`. |
| `typing.is_subtype(a, b)` | Test strict subtyping; dynamic compatibility in source checking is a separate relation. |
| `typing.call(term, ...)`, `term(...)` | Explicitly call the registered callback, forwarding arguments, results and errors. A term without a callback cannot be called. |

Built-in names are `Any`, `Never`, `Unknown`, `Nil`, `Boolean`, `Int64`,
`Float64`, `Number`, `String`, `Table`, `Function`, `Callable`, `Closure`,
`Thread`, and `Userdata`. Arrow terms are subtypes of `Callable`, which is
a subtype of `Closure`, which is a subtype of `Function`.
Names and callbacks live in the owning VM. A callback belongs to its named
term and runs synchronously without yielding. Lookup, term construction,
subtyping, and compilation do not call it.

```lua
local integer = typing.lookup("Int64")
local number = typing.lookup("Number")
assert(typing.is_subtype(integer, number))
local signature = integer -> (integer | typing.lookup("Nil"))
local negate = typing.NewTerm("Negate", function(x) return -x end)
assert(negate(42) == -42)
```

In expressions, `->` is a right-associative operator that binds more loosely
than Lua's `or`. Type terms use `__bor`, `__band`, and `__arrow` for `|`, `&`,
and `->`, respectively. Lua's existing integer bitwise behavior is unchanged.
Arrow dispatch checks the left operand, then the right, and raises an error
when neither metatable has an `__arrow` handler.
