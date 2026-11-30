# Vectorisation and SIMD — the actual boundary

Status: **no vectoriser, no SIMD code generation, no parallelism analysis.**

Cephyr is a scalar-only compiler. This document states exactly what exists,
what is rejected, and what is not implemented, with file/line evidence.
Everything below was verified against the built driver
`build/cephyr-profiles-make/cephyr` (Cephyr 0.1.0) and is locked in by
`tests/test_vectorize_rejection.py`.

## 1. Summary

| Area | State |
| --- | --- |
| Automatic loop vectorisation | **Not implemented.** No pass, no flag, no IR support. |
| SLP / basic-block vectorisation | **Not implemented.** |
| SIMD instruction selection | **Not implemented.** The MIR opcode set has no vector opcodes. |
| Vector types (`vector_size`, `ext_vector_type`) | **Rejected** at parse time. |
| SIMD intrinsic headers (`<immintrin.h>`, `<arm_neon.h>`) | **Rejected**: header not found. |
| SIMD builtins (`__builtin_ia32_*`) | **Rejected**: not a declared function. |
| `#pragma omp simd`, `#pragma GCC ivdep`, `#pragma clang loop vectorize(...)` | **Silently ignored** (defect, see §5). |
| `-O0`/`-O1`/`-O2`/`-O3`/`-Os`/`-Oz`/`-Overify` | **Accepted**, select real scalar pass bundles, **enable no vectorisation** (§2). |
| `-Olearn`/`-Osuper`/`-Ocustom` | **Rejected**: `cephyr.option ... is not implemented`. |
| `-Ofast`, `-O`, `-O4`, `-O9`, `-Og` | **Rejected** as unrecognised options. |
| `-ftree-vectorize`, `-fvectorize`, `-fno-*vectorize`, `-fvect-cost-model=*` | **Rejected** as unrecognised options. |
| `-march=*`, `-msse2`, `-mavx2`, `-mfpu=neon` | **Rejected** as unrecognised options. |
| `-fopenmp`, `<omp.h>` | **Rejected** (option / header not found). |
| Target SIMD capability data (`triples/*.lua`) | **Absent.** |
| Parallelism / dependence analysis | **Not implemented.** |

## 2. What the driver does with optimisation levels

Optimisation levels exist and select real pass bundles
(`src/main.cpp:492-501`, `:713-728`; documented in `--help` at
`src/main.cpp:122-126`):

| Level | MIR rewrites | Blackstone | SandSLAB | FactIR |
| --- | --- | --- | --- | --- |
| `-O0` | off | off | off | default |
| `-O1` | on | on | off | default |
| `-O2`, `-O3` | on | on | on | default |
| `-Os`, `-Oz` | on | on | off | default |
| `-Overify` | on | on | off | on |

Unset (no `-O` flag) keeps the built-in defaults, which are **not** the same
as `-O0`: Blackstone stays on, so `cephyr -S f.c` and `cephyr -S -O0 f.c`
differ.

The levels are real, not aliases. On
`int a(int x){return x & -1;} int b(int x){return x << 0;}` the emitted MIR
keeps `and`/`shl` nodes at `-O0` and folds them away at every higher level.

**None of the levels vectorises.** For each of `-O0 -O1 -O2 -O3 -Os -Oz
-Overify` on a reduction loop, `--emit-mir` contains only `i64`/`ptr` types
and `-S` contains zero `xmm`/`ymm`/`zmm`/`vaddps`/`paddd`/`movdqa`
mnemonics. The pass bundles are scalar graph rewrites, constant folding and
AMD64 constant shortening.

Unimplemented profile names are rejected rather than approximated:

```
$ cephyr -Olearn -fsyntax-only v.c
error[cephyr.option]: optimization profile '-Olearn' is not implemented; use -O0, -O1, -O2, -O3, -Os, -Oz or -Overify
```

`-Ofast`, `-O`, `-O4`, `-O9` and `-Og` are still `unrecognized option`.

In a build with Moonstone analysis compiled in, `-Overify` also emits
advisory `note[cephyr.moonstone.*]` diagnostics (for example
`note[cephyr.moonstone.chisel]`). These are informational, never
error/warning level, and carry no vector content; a Cephyr-only build emits
no diagnostics for `-Overify`.

## 3. What is rejected

### 3.1 Vectorisation and target-ISA flags

All of these exit 1 with `error[cephyr.option]: unrecognized option '<flag>'`:

```
-Ofast -O -O4 -O9 -Og
-ftree-vectorize -fno-tree-vectorize -ftree-slp-vectorize
-fvectorize -fno-vectorize -fvectorize-loops
-fvect-cost-model=dynamic
-march=native -march=x86-64-v3 -march=rv64im
-msse2 -mavx2 -mfpu=neon
-mabi=lp64 -mno-relax
-fopenmp -fopt-info-vec -Rpass=loop-vectorize -fsave-optimization-record
-funsafe-math-optimizations -ffast-math
```

`-march=`/`-mabi=`/`-mno-relax` are rejected even with
`--target=riscv64-linux-gnu`, despite `README.md` mentioning them in the
context of external RV64 linkers; the driver itself has no such options.

`-Wa,ARG,...` and `-Wl,ARG,...` are accepted and forwarded verbatim to the
assembler/linker (`src/main.cpp:496-505`). They do not enable compiler-side
vectorisation; any effect depends entirely on the external tool.

### 3.2 C constructs

| Construct | Result |
| --- | --- |
| `typedef int v4si __attribute__((vector_size(16)));` | `error[cephyr.parse]: GCC declarator extensions are unsupported` |
| `__attribute__((ext_vector_type(4)))` | same |
| `__attribute__((aligned(16)))` on a declarator | same |
| `__attribute__((target("avx2")))` on a function | `error[cephyr.parse]: GCC declaration extensions are unsupported` |
| `__attribute__((simd))` on a statement | `error[cephyr.parse]: expected statement` |
| `#include <immintrin.h>` | `error[cephyr.preprocessor.error]: file 'immintrin.h' not found` |
| `#include <arm_neon.h>` | `error[cephyr.preprocessor.error]: file 'arm_neon.h' not found` |
| `#include <omp.h>` | `error[cephyr.preprocessor.error]: file 'omp.h' not found` |
| `__builtin_ia32_vec_ext_v4si(...)` | `error[cephyr.semantic]: called identifier is not a declared function` |
| `__builtin_assume_aligned(p, 16)` | `error[cephyr.semantic]: called identifier is not a declared function` |
| `__asm__("vaddps ...")` | `error[cephyr.semantic]: called identifier is not a declared function`; inline assembly is unsupported (`src/lower_stmt.cpp:909`) |

The attribute rejections come from the vendored frontend:
`third_party/cparser-iso11/src/CParser.cpp:1191` and `:1954`.

Note that `restrict` **is** accepted (`-fsyntax-only` exit 0). It is parsed
and ignored; nothing consumes it, because there is no dependence analysis.

### 3.3 Configuration and pass selection

| Request | Result |
| --- | --- |
| `[mir] passes = ["vectorize"]` | `error[cephyr.config.pass]: unknown mir pass 'vectorize' in 'mir.passes'` |
| `[profiles.X] passes = ["vectorize"]` | `error[cephyr.qml.config]: unknown native QML phase 'vectorize'` |
| `--qml-pass=vectorize` | `error[cephyr.qml.config]: unknown native QML phase 'vectorize'` |
| `[vectorize] enabled = true` (TOML table) | `error[cephyr.config.unknown-key]: unknown configuration key 'vectorize'` |
| `#pragma cephyr vectorize` | `error[cephyr.sdk.directive]: unknown Cephyr directive 'vectorize' for target 'x86_64-linux-gnu'` |

MIR pass names are validated against the compiled catalog
(`src/config.cpp:817-820`). The catalog contains only scalar graph rewrites
(`mir/*.mirpass`: `add-zero`, `and-all-ones`, `fold-bitwise`,
`fold-wrapping-arithmetic`, …). There is no vector pass and no vector
scheduling class.

## 4. What does not exist in the IR

The Sea-of-Nodes MIR profile is the authoritative opcode/type list.
`MIR.acsem:14` defines the complete value-type set:

```
syntax ValueType = void_type() | i64() | ptr() | func_ptr()
                 | f32() | f64() | f128() | f80();
```

`MIR.acsem:28-47` defines the complete opcode set: `const`, `copy`,
`add`/`sub`/`mul`, integer/float arithmetic, `trunc`/`zext`/`sext`,
scalar `load*`/`store*`, `call`, `br`/`cbr`/`ret`, x87 and varargs helpers.

There is **no** vector type, **no** vector literal, **no** shuffle, **no**
masked/predicated operation, **no** gather/scatter, and **no** packed
arithmetic opcode. A vectoriser has nothing to lower to.

Consequently the emitted code is scalar. For

```c
int sum(int *a, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
```

`cephyr -S` emits 197 lines of stack-based scalar x86-64 with zero
`xmm`/`ymm`/`zmm`/`vaddps`/`paddd`/`movdqa` mnemonics, and `--emit-mir`
shows only `i64`/`ptr` types.

There is also no loop-level optimisation of any kind: loops are lowered
directly to basic blocks with a stack slot per SSA value. Vectorisation
would require at minimum loop canonicalisation, dependence analysis and a
vector register class, none of which exist.

## 5. Silent-ignore defects

One defect remains open (§5.1); the `-O0` observation in §5.2 has since been
resolved by the principal's optimisation-level work.

These are requests that are **accepted with exit 0 and no diagnostic**, then
completely discarded. They are real defects: a user who writes
`#pragma omp simd` has no way to learn that nothing happened.

### 5.1 Vectorisation pragmas are dropped

`#pragma` handling records only the reserved `cephyr` namespace and the
GCC names an SDK plugin explicitly registered:

```c
/* cornerstone/Cephyr/src/preprocess.cpp:538-550 */
const std::string_view space_name(tokens->t[i].name);
if (space_name != "cephyr" && space_name != "GCC")
    return 0;
...
if (space_name == "GCC" &&
    (name.empty() || std::ranges::find(gcc_names, name) == gcc_names.end()))
    return 0;
```

`include/cephyr/CephyrSDK.h:135-136` states the policy explicitly:

> Registers `#pragma cephyr NAME ...`, `#pragma GCC NAME ...`, and their
> `_Pragma` equivalents. Unclaimed GCC pragmas are ignored by the SDK.

Observed: all of the following exit 0 with empty diagnostics, **even with
`-Wall -Wextra -pedantic -Werror`**, and produce assembly byte-identical to
the pragma-free source:

| Directive | Exit |
| --- | --- |
| `#pragma omp simd` | 0, no diagnostic |
| `#pragma omp parallel for reduction(+:s)` | 0, no diagnostic |
| `#pragma GCC ivdep` | 0, no diagnostic |
| `#pragma GCC optimize("O3","tree-vectorize")` | 0, no diagnostic |
| `#pragma GCC target("avx2")` | 0, no diagnostic |
| `#pragma clang loop vectorize(enable)` | 0, no diagnostic |
| `_Pragma("omp simd")` | 0, no diagnostic |
| any unknown `#pragma` | 0, no diagnostic |

Minimal reproducer:

```sh
cat > omp.c <<'EOF'
int f(int *a, int n) {
    int s = 0;
#pragma omp simd
    for (int i = 0; i < n; i++) s += a[i];
    return s;
}
EOF
cephyr -Wall -Wextra -pedantic -Werror -fsyntax-only omp.c; echo $?   # 0, silent
```

Impact: OpenMP/Clang/GCC vectorisation directives are accepted, ignored and
never reported. This is the one place where the boundary is not explicit.
The fix would be a `-Wunknown-pragmas`-style diagnostic (or an explicit
`error[cephyr.vectorize.unsupported]`) for pragmas whose namespaces imply
code generation. That change belongs to `src/preprocess.cpp` and is **not**
made by this worker.

### 5.2 (Resolved) `-O0` was accepted, undocumented and inert

At the time of the first audit `-O0` exited 0 and changed nothing, and was
absent from `--help`. The principal has since implemented real optimisation
levels (`src/main.cpp:492-501`, `:713-728`; help text at `:122-126`), so
`-O0` now disables MIR and Blackstone rewrites and every level is documented.
No action remains for this worker; the behaviour is covered by §2 and by the
`-O` tests in §7.

## 6. Extension points that could carry a future vectoriser

Nothing here is implemented; this is only where the seams are:

- **MIR passes**: `mir/*.mirpass` plus `mir/compile_catalog.py`; adding a
  vector pass requires new opcodes in `MIR.acsem` first.
- **QML phases**: `qml/*.qpass` and `--qml-pass`; the orchestrator rejects
  unknown phase names, so a real phase would need to be registered.
- **Target data**: `triples/*.lua` and `native-packages/*/provider.archdb`
  currently carry no SIMD capability fields.
- **SDK pragma hooks**: `#pragma cephyr NAME` can be claimed by a trusted
  native plugin (`include/cephyr/CephyrSDK.h`), which is the only way today
  to attach a directive to compiler behaviour.

## 7. How this boundary is tested

`tests/test_vectorize_rejection.py` asserts the behaviour above against the
built driver:

- rejected flags exit non-zero with `cephyr.option`;
- rejected C constructs produce the documented diagnostic;
- rejected configuration produces the documented diagnostic code;
- `-O0 -O1 -O2 -O3 -Os -Oz` are accepted with empty stderr; `-Overify` is
  accepted and may print advisory `note[...]` diagnostics but never
  error/warning-level ones (both configurations). All levels are shown to be
  real pass bundles (`and`/`shl` survive at `-O0`, fold above it) and to
  enable no vectorisation (scalar-only MIR types, no SIMD mnemonics);
- `-Olearn -Osuper -Ocustom` are rejected as "not implemented";
- `-Ofast -O -O4 -O9 -Og` are rejected as unrecognised;
- vectorisation pragmas are accepted **silently** (the defect in §5.1) and
  leave code generation unchanged;
- emitted MIR and assembly contain no vector types or SIMD mnemonics.

The test asserts observed behaviour, including the defect. If §5.1 is ever
fixed, the pragma test must be updated to expect the new diagnostic — that
is the intended signal.
