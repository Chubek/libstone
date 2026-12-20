# Typus embedding SDK and API v1

Typus has two different kinds of type judgment:

* **Core**: the dependent kernel checks Typus terms, e.g. a theorem's proof
  inhabits its proposition. Use `infer`, `verify`, `normalize`, `subtype`.
* **Object language**: a specification declares its own AST, types, contexts
  and inference rules, including a ternary `HasType`. Use `infer_object`,
  `verify_object`, or `derive` for any fully specified declared judgment.
  Core inference of an object constructor generally returns its metatype
  (e.g. `Expr`), not the object's inferred type.

The SDK uses the *same* parser, elaborator, kernel and relational engine as
the CLI. It does not duplicate type-checking semantics. It is not a C/SML
parser, Hindley–Milner inference implementation, verified proof kernel or
automatic compiler frontend. The frontend author owns source parsing,
lowering, intended semantics, error reporting, ABI and code generation.

## Python API

Python 3.10+ (standard library). From the repository root:

```sh
export PYTHONPATH="$PWD/moonstone/typus"
python3 -c 'from typus_embed import Session; print(Session().infer("2+3"))'
```

The same symbols are lazily re-exported by `sdk/typus_sdk.py`
(`PYTHONPATH=moonstone/typus/sdk`); the old subprocess client `Typus`
is unchanged in behavior. For that module, use `EmbeddingError` for embedding
errors and `TypusError` for subprocess errors.

### Inline and file-backed books

```python
from typus_embed import Session, TypusError

s = Session.from_source("""
module MyLanguage
primitive Token : Type
signature token : Token
def answer : Int = 42
""", filename="frontend.typ", base_dir=".")

assert s.infer("token") == "Token"
assert s.normalize("answer") == "42"
s.load_source("def next : Int = answer + 1")

# Or start with a checked file:
stlc = Session.from_file("moonstone/typus/examples/STLC.typ")
print(stlc.infer_object('Apply(Lambda("x",TInt,Var("x")),Integer(2))').type)
# TInt
```

The inline virtual filename is used for diagnostics, import resolution and
cycle detection, but is never written to disk. Absolute filenames override
base_directory. A file is deduplicated by canonical identity; inline fragments
are checked each time. Loads are incremental, atomic on rejection, and share
one namespace (the module declaration is a label). Repeated declarations
usually fail. Use `clear()` for a new environment or a separate session for
another language. No kernel changes are published by failed loads.

Each operation gets a fresh normalization fuel budget (default 100,000);
concurrent operations on one Python session are serialized, and different
sessions have independent declaration environments. Rule search also has
the kernel's depth/goal limits. An unsuccessful bounded search is not proof
of unprovability. Kernel rejection raises `TypusError`; malformed API
arguments, invalid artifacts and external solver failures may raise
`ValueError`/`TypeError` or their underlying integration errors.

### Building terms and specifications

```python
from typus_embed import Spec, Term

spec = (Spec("Example")
    .variant("Ty", {"TInt": []})
    .variant("Expr", {"Integer": ["Int"]})
    .variant("Context", {"Empty": []})
    .judgment("HasType", {"G": "Context", "e": "Expr", "T": "Ty"})
    .rule("T_Integer", "HasType(G,Integer(n),TInt)",
          given={"G": "Context", "n": "Int"}))
session = spec.compile()
term = Term.call("Integer", Term.literal(42))
print(session.infer_object(term).type)  # TInt
```

`Spec` supplies `primitive`, `alias`, `signature`, `define`, `theorem`,
`axiom`, `variant`, `record`, `inductive`, `refine`, `compute`, `judgment`,
`rule` and `import_file` builders. For any Typus form, use
`declaration(complete_typus_source)`. A rule builder emits given variables,
premises, then requirements; use raw declaration text for other ordering.
`source()` returns the complete book; `compile()` checks it in a new session.

`Term.name`, `literal`, `call`, `binary`, `lambda_`, `pi`, `sigma`, `arrow`
compose source. `literal` escapes host string values and maps bool, integer and
finite float; raw strings (including `Term(source)`) are intentionally raw
trusted Typus syntax. Do not interpolate untrusted host names or literals.

### Connecting a language frontend

Implement a lowering callback that maps your AST nodes into the constructors
in a Typus book. You can also supply type and context lowering callbacks.

```python
from typus_embed import Language, Session, Term

def lower(node):
    tag, *args = node
    if tag == "integer":
        return Term.call("Integer", Term.literal(args[0]))
    if tag == "add":
        return Term.call("Plus", lower(args[0]), lower(args[1]))
    raise ValueError(f"unknown AST node {tag}")

language = Language(Session.from_file("moonstone/typus/examples/STLC.typ"), lower)
ast = ("add", ("integer", 1), ("integer", 2))
result = language.infer(ast)
assert result.type == "TInt"
assert result.proof["rule"] == "T_Plus"
language.check(ast, "TInt")  # exact HasType judgment, not just first answer
```

The SDK returns a `Judgment(goal, type, type_tree, proof)` from object inference.
The proof is the existing rule-execution tree, not an independently certified
proof term. `verify_object`/object-mode `Language.check` returns the proof tree
for the exact requested type. This matters when rules permit multiple answers.

See runnable [frontends.py](sdk/examples/frontends.py) for three examples:
a small C-like pointer/lvalue language ([Clike.typ](sdk/examples/Clike.typ)),
an annotated monomorphic ML-like core ([MLlike.typ](sdk/examples/MLlike.typ)),
and a dependent proof assistant. Neither example claims full ISO C or full SML.
The C-like sample uses a distinct lvalue judgment; the ML sample implements
typed functions, monomorphic let, products and conditionals. For a proof
assistant, select core mode or invoke `Session.verify` directly:

```python
p = Session.from_source("""
module Logic
theorem identity(P : Prop) : P -> P = lambda x : P => x
""")
assert p.verify("identity", "forall P : Prop. P -> P")
assert p.infer("x", context={"A": "Type", "x": "A"}) == "A"
```

The PTS mode accepts `theory="SystemF"` or another defined theory. Core local
contexts are ordered dictionaries of name-to-type-source pairs; object contexts
are terms (default `Empty`), and can be generated with `Term.call`.

### Operation reference

| Method | Result |
| --- | --- |
| `load_source(source, filename=..., base_dir=...)`, `load_file(path)` | session |
| `clear()`, `summary()` | None, environment metadata |
| `infer(expression, context=None, theory=None)` | displayed normalized core type |
| `verify(expression, expected, context=None, theory=None)` | True or rejection |
| `normalize(expression, context=None, theory=None)` | displayed normal form (structural Peano notation) |
| `subtype(source,target,context=None,theory=None)` | Bool |
| `infer_object(expression,context="Empty",depth=64)` | Judgment |
| `verify_object(expression,expected,context="Empty",depth=64)` | proof dict or rejection |
| `derive(judgment,depth=64)` | proof dict for explicit ground judgment |
| `export()`, `typemap(target=None,xbind_typedefs=None)` | detached JSON-compatible dict |
| `typed_ir(expression,expected=None,backend=None)` | checked closed core expression artifact |
| `replay_ir(artifact)` | True or rejection against current session |
| `generate(backend="c++")`, `asdl()`, `document(format="markdown")` | source text |

TypedIR remains the existing single-expression v1 artifact, not general
object-language T3AC. Replay rechecks against the caller's current trusted
specification, not a file named in the artifact. SMT backend objects may be
supplied explicitly for the documented closed refinement subset; solver trust
and certificate limitations are those of [SMT.md](SMT.md).

## C11 / C++17 ABI (POSIX, CPython)

The native shared library embeds the CPython runtime in the calling application.
It is a persistent native handle, **not** a fork/exec bridge or a native rewrite
of the Python kernel. It needs matching CPython headers and shared library at
build/run time. No Python subprocess is launched. The separate native generator
for supported syntax-directed rules is still available via `generate`.

```sh
cd moonstone/typus
make embed
make test-embed
```

Set `PYTHON_CONFIG=/path/to/python3-config` for a specific CPython. If Python
is installed in a nonstandard prefix, make its shared library discoverable
(e.g. `LD_LIBRARY_PATH="$(python3-config --prefix)/lib"` on Linux).
Use `make install-embed PREFIX="$HOME/.local"` to install the CLI, Python SDK
(`share/typus/sdk`), headers (`include/typus`) and `lib/libtypus_embed.so`.
The SDK directory argument is the repository's `moonstone/typus` or that
installed SDK directory. Set `PYTHONPATH="$HOME/.local/share/typus/sdk"` for
Python consumers.

### C example

```c
#include "typus_embed.h"
#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    typus_session *s = NULL;
    typus_result r = {0};
    int rc = 1;

    if (typus_session_create(argv[1], 0, &s, &r) != TYPUS_OK)
        goto done;
    typus_result_dispose(&r);

    if (typus_load_source(s, "module Demo\ndef answer : Int = 42",
                          "inline.typ", NULL, &r) != TYPUS_OK)
        goto done;
    typus_result_dispose(&r);

    if (typus_infer_core(s, "answer", &r) != TYPUS_OK)
        goto done;
    puts(r.json); /* JSON string: "Int" */
    rc = 0;
done:
    if (r.error) fprintf(stderr, "%s\n", r.error);
    typus_result_dispose(&r);
    typus_session_destroy(s);
    return rc;
}
```

From Typus's directory, save the consumer as `demo.c` and run:

```sh
cc -std=c11 -I embed demo.c -L embed/build -ltypus_embed -o demo
LD_LIBRARY_PATH="$PWD/embed/build:$(python3-config --prefix)/lib" ./demo "$PWD"
```

The interface exposes core inference/checking, object inference/checking and a
versioned JSON dispatcher for other operations. Load inline source with
`typus_load_source`, or a book with `typus_load_file`.

All returned JSON and errors are copied to caller-owned native buffers and must
be released with `typus_result_dispose`. Initialize results to zero, dispose
before reuse, and destroy each session once. A successful load has no JSON
output. No caller buffer is retained. The API accepts NUL-terminated UTF-8
strings; embedded NUL is unsupported. C++ consumers can use the RAII
`typus_embed::Session` from `typus_embed.hpp`, which throws
`std::runtime_error` and supports move-only ownership.

### Versioned JSON requests

```json
{"version":1,"op":"infer_object","args":{"expression":"Integer(42)","context":"Empty"}}
```

Send via `typus_request(session, request, &result)`. The response is the
JSON encoding of the operation's return value; errors use the status and error
fields and never masquerade as success. Operation names and keyword arguments
are those in the Python method reference except direct loads (native load
functions) and Python-only SMT backend objects. Contexts, typemaps, proof trees,
TypedIR and generated source are all ordinary JSON values.

The runtime is initialized once if the host has not already initialized
CPython. Typus does not finalize it; use the main interpreter and do not
finalize/reinitialize Python, unload the embedding library, or destroy a session
while calls are in flight. Calls acquire the GIL, and the Python session
serializes its kernel operations. Use one SDK directory per process; an
already-imported conflicting SDK is rejected. Host Python setup, imports and
runtime configuration are the host's responsibility.

### Trust boundaries

Both APIs execute the actual experimental Typus checker. They do not sandbox
source files, imports, host callbacks, or Python. Only load trusted books;
axioms, primitive declarations, external signatures and user rules remain
trusted. Typus proof search is bounded and first-order; no general proof of
soundness is provided. Typechecking a translated AST establishes only the rules
encoded by the frontend and supplied book, not the correctness of its C/SML
parser, layout, optimizer, runtime or generated machine code.

## Regression tests

```sh
make test
make test-embed
PYTHONPATH=. python3 sdk/examples/frontends.py
```

The embedding tests cover inline/file loads and imports, rollback, persistence,
session isolation, concurrent queries, core proofs, object languages, replay,
type maps, target generation and C/C++ consumers. The legacy suites still run.
