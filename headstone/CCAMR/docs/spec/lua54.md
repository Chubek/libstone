# Lua 5.4 compatibility pin and divergence policy

Status: **specification pin**, not a conformance claim. This document names the
behaviour CCAMR targets. `README.md` and the individual headers say which parts
are actually implemented.

## Exact reference version

CCAMR pins **Lua 5.4.9**, upstream tag `lua-5.4.9` (PUC-Rio), as the
differential reference. This was verified from the local independent
installation:

```sh
$ lua5.4 -v
Lua 5.4.9  Copyright (C) 1994-2026 Lua.org, PUC-Rio
```

If the local reference is older, the harness still runs it but the version is
reported by `tests/conformance/run_conformance.py`; conformance claims require
the pinned version. The previously suggested 5.4.7 fallback is **not** used
here because 5.4.9 is present and verifiable locally. Lua 5.4.8/5.4.9 patch
differences that matter to CCAMR must be captured as corpus cases before the
pin is changed.

Licensing: Lua is distributed by PUC-Rio under the MIT license. CCAMR does not
vendor Lua source. Any future import of Lua code, tests or generated tables
must carry the upstream copyright and MIT notice, must record the exact tag,
and must remain compatible with CCAMR's header-only distribution. Do not copy
the official Lua test suite into this repository.

### Official test-suite hook (opt-in, never vendored)

The explicit CMake option `-DCCAMR_LUA_TESTS_DIR=/path/to/lua-5.4.9/test`
registers `ccamr_lua_upstream` when the user legally supplies a copy of the
PUC-Rio test suite. The suite is read in place, never copied, installed or
committed. `tests/conformance/upstream_manifest.txt` lists the files promoted
into the differential gate; it is empty by default and an empty manifest is an
explicit `SKIP`, not a pass.

Skip semantics for the upstream hook (same `SKIP_RETURN_CODE 77` as the local
corpus so CTest never counts a skip as a pass):

| Condition | Result |
| --- | --- |
| No `lua5.4` reference found | `SKIP` with an explicit message |
| `CCAMR_LUA_TESTS_DIR` unset | CTest not registered |
| Manifest lists no promoted files | `SKIP` with an explicit message |
| Listed file absent from the user's suite copy | per-file `SKIP` |
| CCAMR reports an explicit `unsupported` error | per-file `SKIP` |
| stdout, exit status or stderr class differs otherwise | **failure** |

Promoting a file is a claim that CCAMR produces the same observable output; add
the matching local corpus case at the same time. The local corpus (58 programs
as of this wave: 50 runnable, 8 documented skips) remains the default-gate
differential check; the upstream hook is a place to grow coverage once a
feature is implemented, not evidence that the full suite passes.

### Local corpus skip policy

A corpus program that reference Lua 5.4 accepts but CCAMR deliberately refuses
(or currently gets wrong and is reported) is not deleted and not silently
ignored. It is listed in `tests/conformance/corpus/SKIP.txt` as
`NAME.lua REASON`, one entry per line. The runner:

- reports the program as `SKIP (REASON)` and counts it separately from PASS;
- fails configuration when an entry has no reason, names a missing program, or
  is duplicated, so a typo cannot turn into a silent pass;
- still runs every non-skipped program against the reference, so adding a new
  corpus file cannot hide a regression behind the skip file.

An entry must be removed when the gap is fixed; the program then joins the
default differential gate unchanged. `docs/build.md` records the current counts.

## Numeric configuration

| Property | Target |
| --- | --- |
| Integer type | signed 64-bit, two's complement, wrapping arithmetic |
| `lua_Integer` | `std::int64_t` |
| Float type | IEEE-754 binary64 `double` |
| `lua_Number` | `double` |
| Integer/float distinction | preserved (`math.type` must distinguish) |
| Integer division / modulo | floor semantics and Lua's zero/overflow rules |
| Bitwise operations | 64-bit, unsigned-domain semantics |
| `tostring`/`tonumber` | Lua 5.4 spellings and failure behaviour |
| Numeric string coercion | Lua 5.4 rules, checked at the operation |

CCAMR does **not** target `float`-only, 32-bit integer, long-double or
non-two's-complement configurations. A build that cannot represent this model
is unsupported and must fail the platform check rather than silently change
semantics.

## Platform, ABI and limits assumptions

- Primary validated host: 64-bit little-endian Linux, LP64, GCC/Clang, C++17.
- Planned native targets: amd64, AArch64 and riscv64 with the platform's
  standard C++ ABI; a target is only "supported" when real object/machine code
  is produced and tested (see `backend_status`).
- `CHAR_BIT == 8`; `sizeof(std::int64_t) == 8`; `sizeof(double) == 8`;
  `std::numeric_limits<double>::is_iec559`; two's-complement signed integers.
- `ccamr::Limits` bounds source bytes, tokens, nesting, instructions, VM stack
  and locals. Defaults are implementation limits, not Lua limits, and are
  documented in `diagnostic.hpp`.
- Host locale must not change numeric parsing, formatting or identifier rules.
- Determinism is required for the provided subset. Where Lua leaves table
  iteration order unspecified, tests must not depend on one order unless the
  order is explicitly documented.
- No threads, subprocesses, network or filesystem access are used at consumer
  run time; host libraries expose capabilities only through policy.

## Divergence policy

A divergence is either (a) a known, tested implementation gap that fails
explicitly, or (b) an intentional extension gated off by default. Silent
behavioural differences are bugs. Every promoted feature needs a CCAMR test and,
where practical, a corpus case compared against the pinned Lua.

| Area | Lua 5.4 target | Current CCAMR state | Gate / next step |
| --- | --- | --- | --- |
| Lexing | all keywords, long brackets, numeric literals, escapes | documented grammar, exact spans, `Limits` bounds | keep malformed numerals in `quality_test` and the corpus |
| Parsing | full grammar, precedence, statements | documented grammar incl. labels/goto; attributes partial | extend corpus before claiming a feature |
| Values | nil/bool/int/double/string/table/function/userdata/thread | value model plus heap objects; object results decay to nil from `run()` | embedding transport phase |
| Tables/metatables | full semantics and metamethod fallback | indexed/newindex/arithmetic/comparison/call/len/concat; `__tostring` refused | corpus 27/45; `__tostring` is a documented skip |
| Functions/closures/varargs | full Lua behaviour | closures/upvalues, varargs, multi-results and adjustment | corpus 35/36/37; for-loop capture is a reported gap |
| Control flow | if/while/repeat/for/goto/labels | implemented and differential-tested | corpus 38/44 |
| Multiple results | full adjustment rules | implemented for calls/natives/varargs | corpus 36/37 |
| Errors/pcall | Lua error values, tracebacks, close unwinding | `ccamr::Error` with spans; protected calls are a wave-2 task | corpus 18/19/41/48/50 |
| Standard library | full base/coroutine/package/string/utf8/table/math/io/os/debug | documented subset; iterators, patterns, format and pack implemented; comparator/function replacements refused | corpus 27-50; skips record every refusal |
| GC | incremental generational collector, weak tables, finalizers | bounded mark/sweep; non-generational modes refused | `gc.hpp` tests; generational is a skip |
| VM | Lua 5.4 bytecode semantics | bounded reference stack interpreter on verified bytecode | reference oracle retained; VMWeave later |
| Native backends | amd64/AArch64/riscv64 | `backend_status` reports unavailable | native backend phase; no false claims |
| CLI/REPL | `lua`/`lua -i` behaviour | optional dev tools, linewise, no multiline | keep off by default and outside the consumer interface |
| Serialization | not part of Lua's public ABI | no stable format | versioned after verifier exists |
| Differential gate | corpus grows with each promoted feature | 58 local programs (50 pass / 8 skip), CTest default path, optional upstream hook | add a corpus case for every behaviour change; see below |

Promoted in this wave: `57-pattern-classes.lua` (C-locale `%a %d %s %w %l %u %p
%c %x`, negated classes, classes inside sets, anchored/frontier matches) passes
differentially. `58-error-text.lua` is a *documented* skip: CCAMR's runtime
error strings omit Lua 5.4's position prefix and `(local 'x')`-style variable
names, and formatting a table error object is an explicit refusal, so exact
error text is not yet parity. The gate never counts a skip as a pass.

### Known differential gaps found by the gate

These reproduce against Lua 5.4.9 and are reported to the owning tasks; the
green corpus deliberately does not contain them until they are fixed. They are
runtime/IR gaps, not harness gaps.

| Symptom | Minimal reproduction | Owner |
| --- | --- | --- |
| Native multi-result functions lose all but the first result | `local a,b = string.find("hello","wo")` leaves `b` nil | runtime/stdlib |
| Two adjacent call expressions as arguments drop the earlier call | `print(math.floor(3.7), math.ceil(3.2))` prints only `4` | VM argument lowering |
| `select` over string varargs reports a bad numeric argument | `local function c(...) return select('#', ...) end` | runtime/varargs |
| Generic `for` loses the value result (`nil`) | `for k,v in next,{a=1} do print(v) end` | runtime/iterators |
| Deep left-associative chains overflow the host stack in AST teardown | a `+` chain of ~16000 terms segfaults after a successful parse | frontend/AST ownership |
| For-loop closures share the control variable across iterations | `local f={} for i=1,3 do f[i]=function() return i end end` returns 3,3,3 instead of 1,2,3 | VM (corpus 53) |
| Numeric `for` with a float step keeps integral values typed as integer | `for i=1,2,0.5 do print(i) end` prints `1` instead of `1.0` | VM (corpus 54) |
| `tonumber`/`math.type` reject non-number non-string values instead of returning nil | `tonumber(true)`, `math.type("1")` | stdlib (corpus 55) |
| `__tostring` is not dispatched for heap objects | `tostring(setmetatable({}, {__tostring=...}))` raises | object model (corpus 56) |

Known CLI formatting note: the optional CLI prints integer results as decimal
and floating results with `%.14g`, matching Lua's default `print` spelling for
the covered cases. String results are printed raw. The file mode does not
automatically print a chunk's return values, because Lua scripts do not either.

## Changing the pin

1. Record the new upstream tag and local `lua5.4 -v` output.
2. Re-run the differential corpus and add cases for every changed behaviour.
3. Update this file, `docs/build.md` if commands change, and any `@implstring`
   directives whose promises moved.
4. Do not claim a newer version based only on a version string: the reference
   binary must actually produce the compared output.
