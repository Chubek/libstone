# Typus Python SDK

`typus_sdk.py` wraps the documented Typus CLI; it is not a separate type
checker or a stable in-process kernel API. It requires Python 3.10+ and a
working Typus executable. The default runs the sibling `../typus` script with
the current interpreter. Alternatively configure another compatible CLI.

From `moonstone/typus`:

```sh
PYTHONPATH=sdk python3 sdk/example.py
python3 -m unittest discover -s sdk -p 'test_*.py' -v
```

For an installed executable use `Typus(command=["typus"])`, or specify
`command=["python3", "/absolute/path/to/typus"]`. `command` is an argument
sequence, never a shell string. `cwd` controls the child working directory;
relative book paths resolve there. Imports within books follow Typus's own
rules. `timeout` is seconds (default 30; `None` disables it).

`check`, `normalize`, `infer`, `verify`, and `subtype` return trimmed CLI
output. `derive` and `emit` decode JSON to Python objects. `run(*args)`
provides access to other commands, returning stdout unchanged. A failure raises
`TypusError`, with `command`, `returncode`, `stdout`, and `stderr` attributes;
timeouts and launch failures have no return code. Invalid JSON also raises
`TypusError`. `infer` supports `context`, `theory`, `core`, and `depth`;
`derive` supports `context` and `depth`; `normalize` and `verify` support
`theory`.

Each call starts a new process and reloads the book. Results and diagnostics
are those of the selected CLI version; there is no version negotiation,
persistent session, AST construction, sandbox, or streaming. Book imports
can access local paths, so only process trusted books. A successful derivation
is not an independently certified proof. See `../LANGUAGE.md` for the
checker’s semantic and trust limitations.

## In-process SDK (new)

The persistent SDK is also available through this module:

```python
from typus_sdk import Session, Spec, Term, Language, EmbeddingError

session = Session.from_source("module Demo\ndef answer : Int = 42")
assert session.infer("answer") == "Int"
assert session.verify("answer", "Int")
```

These classes do not fork or call the CLI. `EmbeddingError` is the kernel-query
exception, distinct from the original subprocess `TypusError`.
See [EMBEDDING.md](../EMBEDDING.md) for all operations, native C/C++ API, and
integrating ASTs. Run the runnable examples with
`PYTHONPATH=. python3 sdk/examples/frontends.py` from the Typus directory.
