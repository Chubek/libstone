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
into the differential gate; an empty manifest is an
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
| Every listed test is skipped | entire upstream gate is `SKIP` |

Promoting a file is a claim that CCAMR produces the same observable output; add
the matching local corpus case at the same time. The local corpus (78 programs:
78 passing, no skips) remains the default-gate differential check; the upstream
hook is a place to grow coverage once a feature is implemented, not evidence
that the full suite passes.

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
- Native scalar targets: Linux amd64, AArch64 (AAPCS64), and RV64 (LP64D).
  See `backend_status` for host execution availability.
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
| Tables/metatables | full semantics and metamethod fallback | index/newindex/arithmetic/comparison/call/len/concat, plus `__tostring` in `print` and `tostring` | corpus 27/45/56 |
| Functions/closures/varargs | full Lua behaviour | closures/upvalues, varargs, multi-results and adjustment, fresh loop captures | corpus 35/36/37/53 |
| Control flow | if/while/repeat/for/goto/labels | implemented and differential-tested | corpus 38/44 |
| Multiple results | full adjustment rules | implemented for calls/natives/varargs | corpus 36/37 |
| Errors/pcall | Lua error values, tracebacks, close unwinding | spans, yieldable protected calls, close handlers | corpus 18/19/41/48/50 and `close_unwind_test` |
| Standard library | full base/coroutine/package/string/utf8/table/math/io/os/debug | documented subset includes function-valued sort comparators and pattern replacements | corpus 27–57, with the documented exceptions |
| GC | incremental and generational modes, weak tables, finalizers | both modes operate, with implementation-specific accounting and scheduling | `gc.hpp` tests and corpus 49/59/60 |
| VM | Lua 5.4 semantics | bounded reference interpreter on verified CCAMR bytecode, VMWeave tape prototype | `vm_test` and `backend_test` |
| Native backends | amd64/AArch64/riscv64 | verified scalar subsets on Linux x86-64, AArch64, and RV64 | `native_test`, `native_risc_test`, and QEMU execution of Arm/RISC-V JIT and linked objects |
| CLI/REPL | `lua`/`lua -i` behaviour | optional dev tools, linewise, no multiline | keep off by default and outside the consumer interface |
| Serialization | not part of Lua's public ABI | no stable format | versioned after verifier exists |
| Differential gate | corpus grows with each promoted feature | 78 local programs passing with no skips; the last recorded upstream run passed six of the seven files in `upstream_manifest.txt` (see `docs/STATUS.md`) | add a corpus case for every behavior change |

### Known differential gaps found by the gate

Corpus case 58 now matches exact diagnostic text. Outside the corpus, runtime
errors still differ in details such as `(local 'x')` annotations and
qualification of standard-library function names.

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
