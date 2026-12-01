# SMTLIB2 — Python binding

A **hand-written [`ctypes`](https://docs.python.org/3/library/ctypes.html)
wrapper** around the existing, unchanged C ABI of Headstone SMTLIB2
(`include/smtlib2/smtlib2_c.h`, implemented by the single translation unit
`include/smtlib2/smtlib2_c.cpp`).

> **This is NOT an XBind-generated binding.** `SMTLIB2.xbind` lists Python as a
> *target inventory*, but XBind has **no Python emitter** (see `AGENTS.md`:
> "XBind has no Python emitter, so no Python binding is shipped"). There is
> therefore nothing generated to check in. This binding is written and
> maintained by hand. It calls the same seven C functions as the
> XBind-generated Lua binding in `../lua`; it does not regenerate or replace
> that binding, and it does not modify the C ABI.
>
> It depends only on the Python standard library (`ctypes`, plus `os` and, in
> the test, `subprocess`/`tempfile`). **No pip packages, no network, no build
> system integration.** In particular this directory does **not** edit
> `CMakeLists.txt`; wiring into CTest is left to the maintainer.

## What is wrapped

The SMTLIB2 C ABI is a session-oriented API. The complete, documented export
set (from `smtlib2_c.h`) is wrapped one-for-one:

| C export | Low-level Python (`smtlib2.*`) | High-level (`Session`) |
|---|---|---|
| `smtlib2_session_create` | `session_create()` | `Session()` / `Library.new_session()` |
| `smtlib2_session_destroy` | `session_destroy(p)` | `Session.destroy()` / `close()` / context manager |
| `smtlib2_exited` | `exited(p) -> int` | `Session.exited() -> bool` |
| `smtlib2_version` | `version() -> str` | — (module-level) |
| `smtlib2_execute` | `execute(p, script) -> int` | `Session.execute(script) -> int` |
| `smtlib2_responses` | `responses(p) -> str` | `Session.responses() -> str` |
| `smtlib2_last_error` | `last_error(p) -> str \| None` | `Session.last_error() -> str \| None` |

`smtlib2_status` is an `int`: `SMTLIB2_STATUS_OK = 0`, `SMTLIB2_STATUS_ERROR = 1`.
Errors never masquerade as `sat`/`unsat`; on error `responses()` still holds the
replies emitted before the failing command and `last_error()` holds the
diagnostic (or `None` when the last execute succeeded).

> **Scope note.** The C ABI has **no** `db_load`/`db_create`/`target_create`/
> `assemble`/`encode` family — those belong to a *different* project's C API.
> The SMTLIB2 ABI only exposes the seven session functions above, so that is
> exactly what this wrapper covers. The second target (Python) is delivered as a
> hand-written ctypes binding over this real ABI, not as a generated binding
> over a non-existent surface.

### Exact ctypes signatures

Set directly from `smtlib2_c.h` (the opaque `struct smtlib2_session` is modelled
as an empty `ctypes.Structure`, used only through `POINTER`):

| Symbol | argtypes | restype |
|---|---|---|
| `smtlib2_session_create` | `[]` | `POINTER(smtlib2_session)` |
| `smtlib2_session_destroy` | `[POINTER(smtlib2_session)]` | `None` |
| `smtlib2_exited` | `[POINTER(smtlib2_session)]` | `c_int` |
| `smtlib2_version` | `[]` | `c_char_p` |
| `smtlib2_execute` | `[POINTER(smtlib2_session), c_char_p]` | `c_int` |
| `smtlib2_responses` | `[POINTER(smtlib2_session)]` | `c_char_p` |
| `smtlib2_last_error` | `[POINTER(smtlib2_session)]` | `c_char_p` |

`c_char_p` copies the borrowed C string into an owned Python `bytes` on return,
so returned strings stay valid across later `execute`/`destroy` calls. `NULL`
from `smtlib2_last_error` becomes Python `None`.

### Robustness

- **Library loading**: `SMTLIB2_C_LIB`, an explicit `load(path)` / `Library(path)`,
  or a soname search; clear `LibraryError` if nothing loads.
- **Null arguments**: the C ABI is null-safe; `None` session → `""` / `None` /
  status `1`, `None` script → status `1`. `ctypes` `argtypes` reject wrong Python
  types instead of passing garbage to C. Embedded NUL bytes are rejected before
  reaching C (they would be silently truncated).
- **Error returns**: `session_create` returning `NULL` raises `SMTLIB2Error`;
  a non-zero `execute` status is surfaced with `last_error()`; use-after-destroy
  raises `SMTLIB2Error`. `Session.destroy()` is idempotent and also runs via the
  context manager and `__del__`.

## Usage

```python
import smtlib2

print(smtlib2.version())                       # "0.1.0"

with smtlib2.Session() as session:
    status = session.execute("(assert false)(check-sat)")
    print(status, repr(session.responses()))  # 0 'unsat\n'
    if status == smtlib2.SMTLIB2_STATUS_ERROR:
        print(session.last_error())
    print(session.exited())
```

Low-level one-for-one access (caller owns the handle and must destroy it):

```python
lib = smtlib2.load("/path/to/libsmtlib2_c.so")
p = lib.session_create()
lib.execute(p, "(check-sat)")
print(lib.responses(p))
lib.session_destroy(p)
```

## Build the C ABI shared object

The C ABI is header-only plus one `.cpp`; compile that one file into a shared
object (no link dependencies beyond the C++17 standard library):

```
c++ -std=c++17 -shared -fPIC \
    -I/mnt/nvme/libstone/headstone/SMTLIB2/include \
    /mnt/nvme/libstone/headstone/SMTLIB2/include/smtlib2/smtlib2_c.cpp \
    -o /mnt/warble/tempdir/opencode/libsmtlib2_c.so
```

## Run the test

`test.py` compiles the C ABI into a local shared library (or uses one you
already built) and exercises create / execute / responses / error / exit, plus
null-argument and error-return robustness.

Using a prebuilt library (the documented validation flow):

```
SMTLIB2_C_LIB=/mnt/warble/tempdir/opencode/libsmtlib2_c.so \
    python3 /mnt/nvme/libstone/headstone/SMTLIB2/bindings/python/test.py
```

Or let the test compile the C ABI itself (no `SMTLIB2_C_LIB` set):

```
python3 /mnt/nvme/libstone/headstone/SMTLIB2/bindings/python/test.py
```

Expected output ends with:

```
hand-written ctypes Python binding: ok
```
