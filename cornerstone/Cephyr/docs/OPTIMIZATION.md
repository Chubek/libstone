# Cephyr optimisation profiles and the pass pipeline

This document records **what actually executes** for every optimisation
selector the built driver accepts, with the commands and output that establish
it. Everything below was measured against
`build/cephyr-profiles-make/cephyr` at revision
`de4e2401edde52450892424525fa23e0c65b2d9a` plus the in-flight `-O` ladder in
`src/main.cpp`.

If a selector is accepted but does not change the pipeline, this document says
so. If a selector is rejected, the exact diagnostic is quoted.

---

## 1. Pipeline order

For a C translation unit the driver runs, in this order
(`src/main.cpp`, `compile_unit`):

1. `preprocess`
2. `parse`
3. `lower` — the C→MachineIR lowering, which also applies the **MIR catalog**
   rewrites when `[mir]` is enabled
4. `mir_verify` — only when lowering rewrote the graph
5. `sdk_analyze`
6. `qml_rewrite` — only when a QML pipeline was configured
7. `qml_verify` — only when QML changed the MIR
8. `sdk_rewrite`
9. `blackstone` — when `[blackstone]` is enabled
10. `factir` — when `[factir]` is enabled
11. `native_backend` (which includes the **SandSLAB** immediate-encoding
    passes when `[sandslab]` is enabled)

The order is fixed; profiles select *which* stages run and *which* passes each
stage applies, not the stage order.

The stage names above are the Prolific event names used by
`--moonstone-profile`. **This build was compiled without Prolific**, so the
stage list is taken from the source and the observable effects are evidenced
with `--emit-mir` / `-S` output instead:

```
$ build/cephyr-profiles-make/cephyr --no-factir --moonstone-profile=rep.json \
    --emit-mir -o - opt.c
error[cephyr.moonstone.profile]: Cephyr was built without Prolific profiling support
```

## 2. The `-O` ladder

### 2.1 Accepted selectors

| Selector | MIR catalog (`[mir]`) | Blackstone (`[blackstone]`) | SandSLAB (`[sandslab]`) | FactIR | Moonstone |
| --- | --- | --- | --- | --- | --- |
| *(no `-O` flag)* | **off** | on (all passes) | off | on (all) | off |
| `-O0` | off | **off** | off | on (all) | off |
| `-O1` | on (all) | on (all) | off | on (all) | off |
| `-O2` | on (all) | on (all) | **on (all)** | on (all) | off |
| `-O3` | on (all) | on (all) | **on (all)** | on (all) | off |
| `-Os` | on (all) | on (all) | off | on (all) | off |
| `-Oz` | on (all) | on (all) | off | on (all) | off |
| `-Overify` | on (all) | on (all) | off | on (all) | on, *if built* |

`-O` handling is in `src/main.cpp` (`opts.optimization_level`, applied at
`config.mir/blackstone/sandslab/factir`). Explicit `--mir-opt`,
`--no-mir-opt`, `--blackstone`, `--no-blackstone`, `--sandslab`,
`--no-sandslab`, `--factir`, `--no-factir` and `--moonstone-analyze` are
applied **after** the level, so they override it.

### 2.2 Which levels are real and which are aliases

The ladder maps onto the pass bundles that exist today. It is **not** a
distinct optimisation pipeline per level:

| Level | Behaviour |
| --- | --- |
| `-O0` | Real and distinct: disables both the MIR catalog and Blackstone. |
| `-O1` | Real: enables the MIR catalog and Blackstone. |
| `-O2` | Real: `-O1` plus SandSLAB. |
| `-O3` | **Alias of `-O2`.** Byte-identical output. |
| `-Os` | **Alias of `-O1`.** Byte-identical output. |
| `-Oz` | **Alias of `-Os`/`-O1`.** Byte-identical output. |
| `-Overify` | `-O1` plus FactIR (already on by default) and Moonstone. In a build **without** Moonstone it is byte-identical to `-O1`. |

Evidence:

```
$ B=build/cephyr-profiles-make/cephyr
$ for o in -O0 -O1 -O2 -O3 -Os -Oz -Overify; do
    m=$($B --no-factir --no-cache --emit-mir -o - $o lvl.c | grep -cE '^add |^mul ')
    s=$($B --no-factir --no-cache -S -o - $o lvl.c | grep -c 'movabsq \$0xffffffff')
    echo "$o add+mul=$m sandslab_off=$s"
  done
-O0        add+mul=2 sandslab_off=1
-O1        add+mul=0 sandslab_off=1
-O2        add+mul=0 sandslab_off=0
-O3        add+mul=0 sandslab_off=0
-Os        add+mul=0 sandslab_off=1
-Oz        add+mul=0 sandslab_off=1
-Overify   add+mul=0 sandslab_off=1
```

`lvl.c` is

```c
unsigned long identity(unsigned long x) { return (x + 0UL) * 1UL; }
unsigned long zext(void) { return 0xffffffffUL; }
```

`add+mul` counts surviving `add`/`mul` records in `--emit-mir` (so `0` means
the MIR catalog or Blackstone folded them). `sandslab_off=1` means the
immediate was emitted as `movabsq $0xffffffff`; `0` means SandSLAB rewrote it
to the shorter `.byte 184,255,255,255,255` form.

Byte-identity checks:

```
$ diff <($B --no-factir --no-cache -S -o - -O2 lvl.c) \
       <($B --no-factir --no-cache -S -o - -O3 lvl.c) && echo O2==O3
O2==O3
$ diff <($B --no-factir --no-cache -S -o - -O1 lvl.c) \
       <($B --no-factir --no-cache -S -o - -Os lvl.c) && echo O1==Os
O1==Os
$ diff <($B --no-factir --no-cache -S -o - -Os lvl.c) \
       <($B --no-factir --no-cache -S -o - -Oz lvl.c) && echo Os==Oz
Os==Oz
$ diff <($B --no-factir --no-cache -S -o - -O1 lvl.c) \
       <($B --no-factir --no-cache -S -o - -Overify lvl.c) && echo Overify==O1
Overify==O1
```

### 2.3 The default is not `-O0`

With no `-O` flag the effective defaults are `mir{false}`,
`blackstone{true}`, `sandslab{false}`, `factir{true}`
(`include/cephyr/config.hpp`, `Config`). So the default is
**Blackstone-on, MIR-off**, which is neither `-O0` (both off) nor `-O1`
(both on):

```c
/* d.c */
unsigned long a(unsigned long x) { return x & 0xffffffffffffffffUL; }
unsigned long b(unsigned long x) { return x | 0xffffffffffffffffUL; }
unsigned long c(unsigned long x) { return x * 0UL; }
```

```
$ $B --no-factir --no-cache --emit-mir -o - d.c | grep -E '^function|^and |^or |^mul |^const '
function a ...  and 4 2 3            # MIR catalog off: and-all-ones survives
function b ...  or 4 2 3             # MIR catalog off: or-all-ones survives
function c ...  const 3 0            # Blackstone on: mul-zero folded

$ ... -O0 ... | grep -E '^function|^and |^or |^mul |^const '
function a ...  and 7 5 6            # nothing folded
function b ...  or 7 5 6
function c ...  mul 7 5 6

$ ... -O1 ... | grep -E '^function|^and |^or |^mul |^const '
function a ...  ret 2                # and-all-ones removed
function b ...  const 3 18446744073709551615   # or-all-ones folded
function c ...  const 3 0
```

### 2.4 Rejected selectors

```
$ $B --emit-mir -o - -Og opt.c
error[cephyr.option]: unrecognized option '-Og'
$ $B --emit-mir -o - -Ofast opt.c
error[cephyr.option]: unrecognized option '-Ofast'
$ $B --emit-mir -o - -Olearn opt.c
error[cephyr.option]: optimization profile '-Olearn' is not implemented;
  use -O0, -O1, -O2, -O3, -Os, -Oz or -Overify
```

`-Olearn`, `-Osuper`, `-Ocustom` are rejected explicitly because the machinery
they would need (learned cost models, bounded synthesis, user-supplied
pipelines) does not exist. `-Og` and `-Ofast` are not recognised options at
all. None of these silently falls back to another level.

## 3. Named compilation profiles (`Cephyr.toml`)

The `-O` ladder is a coarse bundle selector. Fine-grained control is a
`Cephyr.toml` profile, selected with `--profile=NAME` or the top-level
`profile = "NAME"` key.

```toml
[profiles.NAME]
target = "aarch64-linux-gnu"   # optional

[profiles.NAME.moonstone]
enabled = true

[profiles.NAME.factir]
enabled = false                # or: passes = ["add-zero", "boolize"]

[profiles.NAME.mir]
passes = ["add-zero", "mul-one"]

[profiles.NAME.blackstone]
passes = ["constant-fold", "identities"]

[profiles.NAME.sandslab]
passes = ["sign-extend-imm32"]
```

Pass names are validated against the catalogs, so an unknown or duplicated
name is a configuration error, not a silent no-op:

```
error[cephyr.config.pass]: unknown mir pass 'verify-graph' in 'profiles.wrong.mir.passes'
error[cephyr.config.pass]: duplicate blackstone pass 'identities' in 'profiles.wrong.blackstone.passes'
```

### 3.1 MIR catalog (28 passes)

From `mir_catalog.hpp` (generated from `mir/*.mirpass` by
`mir/compile_catalog.py`):

`add-zero`, `and-all-ones`, `and-self`, `and-zero`, `ashr-zero-count`,
`div-s-one`, `div-u-one`, `eq-self`, `fold-bitwise`,
`fold-integer-comparisons`, `fold-shifts`, `fold-unchecked-division`,
`fold-wrapping-arithmetic`, `lshr-zero-count`, `mul-one`, `mul-zero`,
`or-all-ones`, `or-self`, `or-zero`, `rem-s-one`, `rem-u-one`,
`shl-zero-count`, `slt-self`, `sub-self`, `sub-zero`, `ult-self`,
`xor-self`, `xor-zero`.

### 3.2 Blackstone passes (4)

`constant-fold`, `identities`, `coalesce-copies`, `remove-dead-constants`
(`src/rewrite_passes.hpp`).

### 3.3 SandSLAB passes (2)

`zero-extend-imm32`, `sign-extend-imm32` (`src/rewrite_passes.hpp`). These run
inside the native backend and change assembly/encoding, not MachineIR.

### 3.4 FactIR passes (2)

`add-zero`, `boolize`. FactIR is an analysis/proof stage; `passes = []` keeps
the analysis but disables the rewrite obligations.

## 4. QML profiles

QML is a separate, data-driven stage that runs *after* lowering and *before*
Blackstone (step 6 above). Its profile schema is
(`src/config.cpp`, `read_profiles`):

```toml
[qml]
profile = "guarded"            # default QML profile, or use --profile=

[profiles.NAME]
passes = ["canonicalize", "strength_reduce", "guarded_reduce", "guarded_check"]
files  = ["../NativeGuardedReduce.qpass"]   # resolved relative to this file
fuel   = 64                                 # module-wide rewrite budget
parameters = { guarded_reduce = { fuel = 16 } }   # per-phase cap
```

The built-in native phases are `canonicalize`, `strength_reduce` and
`integer_reduce` (`qml/NativeCanonicalize.qpass`,
`qml/NativeStrengthReduce.qpass`, compiled into `builtin.qmb`). Any other phase
name only exists if a `files` fragment defines it:

```
$ $B --emit-mir -o - --qml-pass=guarded_reduce opt.c
error[cephyr.qml.config]: unknown native QML phase 'guarded_reduce'
```

### 4.1 The `guarded` profile (new)

`qml/profiles/guarded.toml` composes the two shipped phases with a new
analysis-guarded phase and its postcondition:

```
canonicalize -> strength_reduce -> guarded_reduce -> guarded_check
```

`guarded_reduce` (`qml/NativeGuardedReduce.qpass`) folds
`x & m -> m` and `x | m -> x` when the block-local known-bits analysis proves
that every bit `m` can set is a known-one bit of `x`. That is the *reverse*
fact direction from `integer_reduce`'s `masked_by(?x, ?mask)`, so the two
phases are complementary rather than duplicates.

`guarded_check` states the same fact as a rejection rule. Running it without
`guarded_reduce` therefore fails loudly on exactly the sites the analysis
proved:

```
$ $B --no-factir --emit-mir -o - --qml-pass=guarded_check \
    --qml-file=cornerstone/Cephyr/qml/NativeGuardedReduce.qpass opt.c
opt.c:53: error[cephyr.qml.reject]: QML phase 'guarded_check' rejected MachineIR by rule 'residual_masked_and'
$ echo $?
1

The reported line number is the MachineIR record line inside the printed
module, not the C source line.
```

Evidence that the profile composes all four phases (Blackstone disabled so the
QML stage is the only thing folding):

```c
/* opt.c */
unsigned long identity(unsigned long x) { return (x + 0UL) * 1UL; }
unsigned long doubling(unsigned long x) { return x * 2UL; }
unsigned long absorb(unsigned long y)   { return (y | 255UL) & 255UL; }
```

```
$ $B --no-factir --no-blackstone --emit-mir -o - opt.c | grep -E '^function|^add |^mul |^and |^or |^const '
function identity ... const 4 0 / add 7 5 6 / const 8 1 / mul 11 9 10   # untouched
function doubling ... mul 7 5 6
function absorb   ... or 7 5 6 / and 11 9 10

$ $B --no-factir --no-blackstone --emit-mir -o - \
    --config cornerstone/Cephyr/qml/profiles/guarded.toml opt.c \
  | grep -E '^function|^add |^mul |^and |^or |^const '
function identity ... const 4 0 / const 8 1 / ret 12      # canonicalize
function doubling ... add 7 5 5                            # strength_reduce
function absorb   ... or 7 5 6 / ret 12                    # guarded_reduce
```

`tests/test_qml_pipeline.py` asserts exactly these transitions against the
built driver, including the negative cases (a mask the analysis cannot prove
must not be folded) and the `cephyr.qml.reject` / `cephyr.qml.fuel`
diagnostics.

## 5. What is *not* implemented

Stated explicitly so that no selector is mistaken for more than it is:

- There is no per-level pipeline difference beyond the pass-bundle table in
  §2.1. `-O2`/`-O3` and `-O1`/`-Os`/`-Oz` are aliases.
- There is no inliner, no loop optimiser, no vectoriser and no register
  allocator driven by `-O`; the ladder only toggles the MIR catalog,
  Blackstone and SandSLAB.
- `-Olearn`, `-Osuper`, `-Ocustom` are rejected, not approximated.
- `-Overify` only adds Moonstone when the binary was built with
  `CEPHYR_WITH_MOONSTONE_ANALYSIS`; otherwise it is `-O1`.
- QML `fuel` exhaustion is a hard error (`cephyr.qml.fuel`), never a silent
  early stop.
