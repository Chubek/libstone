# Profiling and cost models in Cephyr

This document states exactly what profiling and cost-model support exists in the
Cephyr driver today, with file/line evidence, and what does not exist. Every
claim below was checked against the built driver
`build/cephyr-profiles-make/cephyr` (Cephyr 0.1.0) and against the sources at
`cornerstone/Cephyr`.

The short version:

| Feature | Status |
| --- | --- |
| `-fprofile-generate` / `-fprofile-generate=PATH` | **Rejected** (`cephyr.option`) |
| `-fprofile-use` / `-fprofile-use=PATH` | **Rejected** (`cephyr.option`) |
| `-fprofile-arcs`, `-ftest-coverage`, `--coverage`, `-pg` | **Rejected** (`cephyr.option`) |
| `-fprofile-correction`, `-fbranch-probabilities`, `-fauto-profile` | **Rejected** (`cephyr.option`) |
| Any cost-model flag (`--cost-model`, `-fcost-model`, `--emit-costs`, `--mca`) | **Rejected** (`cephyr.option`) |
| `--profile NAME` (compilation profile) | Implemented; **not** profiling |
| `--moonstone-profile=FILE` (Prolific phase profile) | Implemented behind an optional build; rejected without Prolific, accepted with it (§3) |
| `-O0`..`-Oz`, `-Overify` | Implemented; they select pass bundles, **not** PGO |
| `-Olearn`, `-Osuper`, `-Ocustom` | **Rejected**: `is not implemented` |
| Runtime PGO, `.gcda`/`.gcno`, branch probabilities, profile-driven inlining | **Not implemented** |
| Instruction/region cost model wired into the driver | **Not implemented** |

There is no PGO in Cephyr. The two things that carry the word "profile" in the
driver are a *compilation profile* (a named bundle of pass/target settings) and
an *optional compiler phase profile* (a JSON event stream from Moonstone
Prolific). Neither is a program profile used to guide optimisation.

## 1. `-fprofile-generate` and `-fprofile-use` are rejected

`src/main.cpp` parses a fixed option grammar. The final `else` branch of
`parse_options` rejects anything it does not recognise:

```
src/main.cpp:512        } else {
src/main.cpp:513            diag.error("cephyr.option", "unrecognized option '" + std::string(token) + "'");
src/main.cpp:514        }
```

No branch matches `-fprofile-*`, `--coverage`, `-pg`, `-ftest-coverage`,
`-fprofile-arcs`, `-fbranch-probabilities` or `-fauto-profile`. Each is
therefore an `unrecognized option` error with exit status 1, before any C input
is read. `-fprofile-use=PATH` is rejected as a whole token, so the `PATH` is not
consumed and no profile file is ever opened.

Observed behaviour (commands and results are asserted by
`tests/test_profile_flags.py`):

```
$ cephyr -fprofile-generate -fsyntax-only t.c
error[cephyr.option]: unrecognized option '-fprofile-generate'
$ echo $?
1

$ cephyr -fprofile-use=/tmp/app.profdata -fsyntax-only t.c
error[cephyr.option]: unrecognized option '-fprofile-use=/tmp/app.profdata'
$ echo $?
1
```

No `.gcda`, `.gcno`, `.profdata`, `.profraw` or any other instrumentation
artifact is produced. Because the error is raised during option parsing,
`--help` does not rescue the invocation (`cephyr -fprofile-generate --help`
still exits 1).

This is deliberate: the driver has no instrumentation pass, no counter runtime,
no profile reader and no profile-driven heuristic. Accepting these flags and
ignoring them would silently promise an optimisation that cannot happen, so
they are rejected.

## 2. `--profile NAME` is a compilation profile, not profiling

`--profile NAME` selects an entry from `[profiles.<name>]` in `Cephyr.toml`.
A profile is a named bundle of target and pipeline settings:

```
Cephyr.toml:79   # Compilation profiles. Omitting a stage inherits its global setting.
Cephyr.toml:83   [profiles.rv64-checked]
Cephyr.toml:84   target = "riscv64-linux-gnu"
Cephyr.toml:85   passes = ["strength_reduce"]
Cephyr.toml:88   [profiles.rv64-checked.mir]
Cephyr.toml:89   passes = ["add-zero", "fold-bitwise"]
```

Selection and application: `src/main.cpp:624-636` (`profile_name`,
`selected_profile`) and `src/main.cpp:658-666` (target and pass selection).
Configuration parsing and validation: `src/config.cpp:829-881`
(`read_profiles`), including the unknown-name check at `src/config.cpp:879-882`.

This has nothing to do with execution counts. It does not read or write any
profile data, and it is not a PGO control.

### 2.1 One conditional silent acceptance (reported to the Principal)

`src/main.cpp:667-681` deliberately keeps a legacy behaviour:

```
src/main.cpp:672        // QML-only configurations historically ignored unused profile names
src/main.cpp:673        // in frontend-only invocations. Keep that behavior for old files.
src/main.cpp:674        if (compilation_profiles || rewrites_c(opts)) {
```

`compilation_profiles` is true only when the configuration declares a global
`profile` or at least one profile with compilation settings
(`include/cephyr/config.hpp:38-40`, `CompileProfile::compilation_settings`).

Consequence: with a configuration whose profiles are QML-only, and a
frontend-only stage (`-E`, `-fsyntax-only`, `--emit-ast`), an unknown
`--profile` name is accepted with **no diagnostic and exit status 0**:

```
$ cat Cephyr.toml
target = "x86_64-linux-gnu"
[profiles.qonly]
passes = ["canonicalize"]

$ cephyr --profile=missing -fsyntax-only t.c
$ echo $?
0
```

The same invocation with a code-generating stage is rejected:

```
$ cephyr --profile=missing -S t.c -o /dev/null
Cephyr.toml: error[cephyr.qml.profile]: unknown QML profile 'missing'
$ echo $?
1
```

and a configuration that declares compilation settings is rejected even for
`-fsyntax-only`:

```
$ cephyr --profile=missing -fsyntax-only t.c
Cephyr.toml: error[cephyr.config.profile]: unknown compilation profile 'missing'
$ echo $?
1
```

The behaviour is intentional per the source comment, but it is silent: the user
asked for a profile that does not exist and received no feedback. It is
recorded here and in `tests/test_profile_flags.py` as the *current* behaviour,
not as desirable behaviour. The Principal owns any change to
`src/main.cpp`; this worker does not.

## 3. `--moonstone-profile=FILE` — the only real profiling facility

`--moonstone-profile=FILE` writes a bounded compiler phase profile (a JSON event
stream) collected by Moonstone **Prolific**. It is opt-in at build time.

Driver handling, `src/main.cpp:436-441`:

```
src/main.cpp:436        } else if (option("--moonstone-profile")) {
src/main.cpp:437            opts.profile_output = argument("--moonstone-profile");
src/main.cpp:438            if (!moonstone_tools::profile_available())
src/main.cpp:439                diag.error("cephyr.moonstone.profile", "Cephyr was built without Prolific profiling support");
src/main.cpp:440            if (opts.profile_output == "-")
src/main.cpp:441                diag.error("cephyr.moonstone.profile", "profiling requires a file, not standard output");
```

Availability is a compile-time constant, `src/moonstone_tools.cpp:322-329`:

```
src/moonstone_tools.cpp:322  bool profile_available() noexcept
src/moonstone_tools.cpp:323  {
src/moonstone_tools.cpp:324  #if CEPHYR_HAVE_PROLIFIC
src/moonstone_tools.cpp:325      return true;
src/moonstone_tools.cpp:326  #else
src/moonstone_tools.cpp:327      return false;
```

### 3.1 The behaviour depends on whether Prolific was built in

`--moonstone-profile=-` (standard output) is rejected in **every** build, but the
reason reported alongside it depends on the build. Because the request always
fails, it is a safe probe for which configuration a driver is:

```
$ cephyr --moonstone-profile=- -fsyntax-only t.c    # build WITHOUT Prolific
error[cephyr.moonstone.profile]: Cephyr was built without Prolific profiling support
error[cephyr.moonstone.profile]: profiling requires a file, not standard output

$ cephyr --moonstone-profile=- -fsyntax-only t.c    # build WITH Prolific
error[cephyr.moonstone.profile]: profiling requires a file, not standard output
```

The discriminator is the `Cephyr was built without Prolific profiling support`
message. Both observed configurations exist in the tree:

**Build without Prolific** (`CEPHYR_ENABLE_MOONSTONE=OFF`, for example
`build/cephyr-profiles-make` and `build/cephyr-session`). `CEPHYR_HAVE_PROLIFIC`
is undefined, so every `--moonstone-profile` request is rejected:

```
$ cephyr --moonstone-profile=/tmp/p.json -fsyntax-only t.c
error[cephyr.moonstone.profile]: Cephyr was built without Prolific profiling support
$ echo $?
1
$ ls /tmp/p.json
ls: cannot access '/tmp/p.json': No such file or directory
```

**Build with Prolific** (the aggregate LibStone root build, for example
`build/libstone-root/cornerstone/Cephyr/cephyr`). A file destination is
accepted and a report is written:

```
$ cephyr --moonstone-profile=/tmp/report.json -fsyntax-only t.c
$ echo $?
0
$ head -c 120 /tmp/report.json
{"schema":"moonstone.prolific/1","created_unix_ns":…,"complete":true,"rejected":0,"open_spans":0,…
```

and the report is written *beside* the compiler output, not instead of it:

```
$ cephyr --moonstone-profile=/tmp/report.json -S t.c -o /tmp/out.s
$ echo $?
0
$ ls -l /tmp/out.s /tmp/report.json     # both exist
```

`--moonstone-profile=-` still fails in a Prolific build, so a rejection there is
never a sign that the build lacks the feature.

Because `parse_options` returns false once any error is recorded
(`src/main.cpp:564`) and the compile path is guarded on that result
(`src/main.cpp:2039-2045`), the *destination-collision* checks are only reached
in a Prolific build:

```
src/main.cpp:954   bool can_publish_profile(const Options &opts, Diagnostics &diag)
src/main.cpp:960       if (!config.empty() && same_file(profile, config)) {
src/main.cpp:961           diag.error("cephyr.moonstone.profile", "profile would overwrite the configuration file", ...
src/main.cpp:981       diag.error("cephyr.moonstone.profile", "profile and compiler output must be different files", ...
```

### 3.2 What a Prolific profile contains

Per `docs/moonstone-tools.md:22-32`, the report is an event stream with lexical
spans (stage begin/end, source names), a `complete` field describing collection
completeness, and a `cephyr.result` event carrying the compilation outcome. It
records what the compiler did and how long it took. It is **not** a program
profile: it contains no basic-block execution counts, no branch probabilities
and no call frequencies, and it is never consumed by the optimiser.

The regression test for the enabled case is
`tests/test_qml_driver.py:346-365` (`test_multifile_configuration_and_timing`),
which skips when the build lacks Prolific.

## 4. Cost models

There is no cost model in the Cephyr driver.

* No option in `src/main.cpp` names a cost, a target cost, an optimisation
  level or a microarchitecture analyser. `--cost-model`, `-fcost-model`,
  `--emit-costs` and `--mca` are all `unrecognized option` errors
  (`src/main.cpp:512-514`).
* The only occurrence of "cost" in `src/` is a synthesis *budget* in the
  optional Moonstone analysis, `src/moonstone_analysis.cpp:549`:
  `"No independently validated cheaper expression within the grammar and cost bound"`.
  That "cost" is an operation-count bound for the closed-expression
  synthesizer (`problem.budget` at `src/moonstone_analysis.cpp:534`), not a
  machine cost model. The synthesized expression is reported and explicitly
  not applied (`src/moonstone_analysis.cpp:544`).
* `novostone/CostCC/CostCC.cpp` implements a feature-based cost model
  (`novostone::cost::features`, `heuristic`, `Model::estimate`, `Model::train`),
  but Cephyr does not link it. The Cephyr library sources list only
  `novostone/Datalog/Datalog.cpp` (`CMakeLists.txt:196`); there is no reference
  to `CostCC` anywhere under `cornerstone/Cephyr`. CostCC is reachable only
  from novostone's own tools and tests.

So: instruction selection, scheduling and rewriting in Cephyr run without a
cost model. Nothing in the driver can be asked to prefer one sequence over
another on cost grounds.

## 5. Optimisation-level flags

`-O0`, `-O1`, `-O2`, `-O3`, `-Os`, `-Oz` and `-Overify` are accepted and map to
real pass bundles. `-Olearn`, `-Osuper` and `-Ocustom` are recognised and
rejected explicitly because the machinery they imply does not exist. `-O`,
`-Og`, `-Ofast`, `-flto`, `-O4` and `-O9` are not recognised at all.

### 5.1 Accepted levels

```
src/main.cpp:487        } else if (token == "-O0" || token == "-O1" || token == "-O2" || token == "-O3" ||
src/main.cpp:488                   token == "-Os" || token == "-Oz" || token == "-Overify") {
src/main.cpp:489            opts.optimization_level = std::string(token);
```

The mapping is applied in `configure`, `src/main.cpp:708-721`:

```
src/main.cpp:708    // -O levels select the real pass bundles that exist today. Explicit
src/main.cpp:709    // --mir-opt/--blackstone/--sandslab/--moonstone-analyze options below
src/main.cpp:710    // still override the selected level.
src/main.cpp:713        const bool optimized = level != "-O0";
src/main.cpp:714        config.mir = PassSelection{optimized};
src/main.cpp:715        config.blackstone = PassSelection{optimized};
src/main.cpp:716        config.sandslab = PassSelection{level == "-O2" || level == "-O3"};
src/main.cpp:717        if (level == "-Overify") {
src/main.cpp:718            config.factir = PassSelection{true};
src/main.cpp:719  #ifdef CEPHYR_WITH_MOONSTONE_ANALYSIS
src/main.cpp:720            config.moonstone = true;
src/main.cpp:721  #endif
```

Defaults for comparison (`include/cephyr/config.hpp:81`): FactIR on, MIR off,
Blackstone on, SandSLAB off, Moonstone analysis off.

| Level | MIR (Sea-of-Nodes) | Blackstone | SandSLAB | FactIR | Moonstone analysis |
| --- | --- | --- | --- | --- | --- |
| no `-O` | default (off) | default (on) | default (off) | default (on) | default (off) |
| `-O0` | **off** | **off** | off | unchanged (on) | off |
| `-O1` | on | on | off | unchanged (on) | off |
| `-O2` | on | on | **on** | unchanged (on) | off |
| `-O3` | on | on | **on** | unchanged (on) | off |
| `-Os` | on | on | off | unchanged (on) | off |
| `-Oz` | on | on | off | unchanged (on) | off |
| `-Overify` | on | on | off | **on (explicit)** | **on if built with it** |

Notes on the table:

* `-O0` is not "do nothing": it *disables* Blackstone, which is otherwise on by
  default. The default bundle and `-O0` therefore produce different MIR.
* `-Os` and `-Oz` select exactly the `-O1` bundle. There is no size-specific
  cost model, so the two levels cannot differ from `-O1`; the help text says so
  explicitly (`-Os, -Oz  As -O1 (no size-specific cost model exists yet)`).
* `-Overify` is the `-O1` bundle plus an explicit FactIR selection and, in
  builds compiled with Moonstone analysis, the advisory analysis. It does not
  enable SandSLAB. In this build (`CEPHYR_ENABLE_MOONSTONE=OFF`) the Moonstone
  part is compiled out and `-Overify` behaves as `-O1` + FactIR.
* Explicit CLI toggles are applied after the level (`src/main.cpp:729-738`), so
  `-O0 --mir-opt` runs MIR optimisation and `-O1 --no-mir-opt` does not.

Verified observable behaviour: for
`unsigned long f(unsigned long x) { return x & -1UL; }` and
`unsigned long g(unsigned long x) { return x << 0; }`, `--emit-mir` keeps the
`and` and `shl` nodes at `-O0` and folds them at `-O1` and every higher level.
`tests/test_profile_flags.py::test_optimisation_levels_select_real_pass_bundles`
asserts exactly this.

### 5.2 Rejected levels

```
src/main.cpp:490        } else if (token == "-Olearn" || token == "-Osuper" || token == "-Ocustom") {
src/main.cpp:491            // These profiles require machinery Cephyr does not have (learned
src/main.cpp:492            // cost models, bounded synthesis, user-supplied pipelines). Reject
src/main.cpp:493            // them explicitly instead of silently selecting a different level.
src/main.cpp:494            diag.error("cephyr.option",
src/main.cpp:495                       "optimization profile '" + std::string(token) +
src/main.cpp:496                           "' is not implemented; use -O0, -O1, -O2, -O3, -Os, -Oz or -Overify");
```

```
$ cephyr -Olearn -fsyntax-only t.c
error[cephyr.option]: optimization profile '-Olearn' is not implemented; use -O0, -O1, -O2, -O3, -Os, -Oz or -Overify
$ echo $?
1
```

`-Olearn` would need a learned cost model, `-Osuper` bounded synthesis, and
`-Ocustom` a user-supplied pipeline. None exists, so all three are rejected
rather than silently mapped onto a lower level.

### 5.3 Still inert

`-Wall`, `-Wextra` and `-pedantic` are accepted and add no passes
(`src/main.cpp:483-485`): the frontend always enables its full diagnostic set.

### 5.4 No PGO or cost model at any level

No `-O` level reads or writes a program profile, and none consults a cost
model. The levels only toggle the pass bundles listed above. `-Os`/`-Oz` in
particular cannot be cost-driven because no size cost model exists, and
`-Olearn` is rejected for the same reason. See §1 (no PGO flags) and §4 (no
cost model) for the evidence.

## 6. What would be needed for real PGO

For the record, and to keep the boundary explicit, none of the following
exists:

1. an instrumentation pass that inserts counters or value profiling;
2. a runtime counter section and a merge/dump library;
3. a profile reader and a stable on-disk profile format;
4. branch-probability and call-frequency annotations on MIR;
5. profile-driven inlining, block layout, register allocation or scheduling;
6. a cost model that consumes measured data.

Until all of (1)-(3) exist, `-fprofile-generate`/`-fprofile-use` must stay
rejected. The honest deliverable is the rejection plus this document, not a
flag that appears to work.

## 7. Regression coverage

`tests/test_profile_flags.py` asserts the behaviour described above against a
real driver:

* every rejected PGO/coverage/cost flag exits 1 with
  `unrecognized option '<flag>'` and creates no artifact;
* `-fprofile-use=PATH` is rejected as one token and `PATH` is not consumed;
* `--moonstone-profile` is probed once per run with `--moonstone-profile=-`,
  then: without Prolific the flag is rejected with
  `Cephyr was built without Prolific profiling support` and writes no file;
  with Prolific `--moonstone-profile=FILE` exits 0 and writes a
  `moonstone.prolific/1` report while the requested assembly is still produced,
  and `--moonstone-profile=-` is rejected with only the standard-output
  restriction. Both configurations are therefore asserted;
* `-O0`..`-Oz`/`-Overify` are accepted and select real pass bundles (verified
  through MIR folding at `-O1` and above, and through `-O0` differing from the
  default Blackstone bundle); `-Olearn`/`-Osuper`/`-Ocustom` are rejected with
  `is not implemented`; `-O`/`-Og`/`-Ofast`/`-flto`/`-O4`/`-O9` are rejected as
  unrecognised; `-Wall`/`-Wextra`/`-pedantic` are accepted and inert;
* `--profile=<unknown>` is silently accepted only in the QML-only
  frontend-only case described in §2.1, and rejected with
  `cephyr.qml.profile` or `cephyr.config.profile` otherwise;
* `--help` advertises `--profile` and `--moonstone-profile` and does not
  advertise any PGO or cost-model flag.

Run it with:

```sh
python3 tests/test_profile_flags.py                      # default build path
python3 tests/test_profile_flags.py <path-to-cephyr>     # explicit driver
```
