# Cephyr libc

This directory provides a subset of the C11 library for static AMD64, AArch64,
and RV64IM Linux LP64 programs. `build.sh` uses an independently configured
trusted target compiler; the library never falls back to host headers or host libc.

```sh
CC=/path/to/riscv64-linux-gnu-gcc AR=/path/to/ar \
  CEPHYR_LIBC_TARGET=riscv64-linux-gnu \
  CEPHYR_LIBC_TARGET_FLAGS='-march=rv64im -mabi=lp64' \
  ./build.sh /path/to/output
```

Without a target override, `build.sh` builds for `x86_64-linux-gnu`.
The output is `libc.a` plus a separate `crt0.o`. All C sources are compiled
with `-ffreestanding -fno-builtin -nostdinc`. The bootstrap compiler emits
freestanding objects only; none of its runtime libraries are linked.

## Implemented surface

- A minimal freestanding header view at `freestanding/include`, containing
  exactly the C11 §4p6 headers. It is selected by `include_mode =
  "freestanding"` (the default for a freestanding environment); see
  [environment selection](../docs/ENVIRONMENT.md). The hosted headers in
  `include/` are not exposed by that view.
- C11 scalar/type headers for the LP64 data model, with target-specific plain `char`,
  floating-point format limits in `<float.h>`, and the alternative spellings
  from `<iso646.h>`. A format reported by `<float.h>` is not a frontend
  code-generation guarantee. `FLT_ROUNDS` reflects the hardware rounding mode
  on AMD64 and AArch64; RV64IM uses fixed round-to-nearest (`FLT_ROUNDS == 1`).
- C11 §7.6 `<fenv.h>` on all three targets. RV64IM supports only
  `FE_TONEAREST` and has no exception flags (`FE_ALL_EXCEPT == 0`). This does
  not enable `#pragma STDC FENV_ACCESS` or Annex F in the frontend.
- ASCII `ctype` functions and the §7.30 wide classification and mapping
  functions (`<wctype.h>`) in the C locale.
- The C memory/string functions, plus `strnlen`; collation uses the C locale.
- All §7.29.4.2–6 wide string and memory operations, including independent
  `wcstok` cursors and C-locale collation. Wide memory operations preserve
  any `wchar_t` value, whether or not it encodes as external text.
- C11 §7.11 localization: `setlocale` and `localeconv` support the ASCII `C`
  locale only. `POSIX` is an alias, and the native locale selected by `""` is
  always `C`. The §7.22.7–8 multibyte/wide conversions use this stateless,
  single-byte encoding and reject non-ASCII input with `EILSEQ`. The four
  §7.28 `<uchar.h>` functions and the §7.29.6 restartable `<wchar.h>`
  conversions use the same encoding. A UTF-16 leading surrogate can be
  pending in `c16rtomb`, but no supplementary character is representable.
- All of §7.27 `<time.h>` and §7.29.5 `wcsftime`. `time` and `timespec_get`
  use the Linux realtime clock; `clock` uses process CPU time in microseconds.
  Calendar time is signed 64-bit Unix time, with Gregorian conversion,
  local time fixed to UTC, and no DST, `TZ` database, or leap-second tracking.
- §7.13 `<setjmp.h>` for external target C compilers, including AMD64 SysV,
  AArch64 AAPCS64, and soft-float RV64 LP64. This is plain ISO `setjmp`:
  no signal-mask restoration, `sigsetjmp`, or shadow-stack integration.
- §7.14 `<signal.h>` with `signal`, `raise`, the six ISO C signals, and
  `sig_atomic_t` with matching §7.20.3 limits in `<stdint.h>`. Dispositions
  apply to both `raise` and Linux delivery from outside the program. Handler
  registrations persist; Linux blocks the delivered signal in its handler.
  No POSIX signal APIs are exposed. See [signal details](RUNTIME.md#signals).
- §7.22 general utilities: integer text conversion with base detection and
  `ERANGE`, integer absolute value/division, `qsort`, `bsearch`, deterministic
  `rand`/`srand`, `getenv`, `system`, `aligned_alloc` and the other allocation functions,
  and separate `atexit`/`at_quick_exit` handler lists. The shared integer
   parser also handles `wcstol`, `wcstoll`, `wcstoul`, `wcstoull`, `wcstoimax`,
   and `wcstoumax` (§7.29.4.1.2 and §7.8.2.4).
- Floating text conversion (§§7.22.1.1, 7.22.1.3, 7.29.4.1.1):
  `atof`, `strtof`, `strtod`, `strtold`, and the corresponding wide `wcsto*`
  functions accept decimal and hexadecimal forms, infinity, and quiet NaN
  in the C locale. Each conversion rounds directly to its destination
  format. The archive supplies them on all three targets. Cephyr's headers
  expose only the supported return types for its native ABI.
  See [range and rounding details](RUNTIME.md#floating-text-conversion).
- §7.12 `<math.h>`: the exactly-representable subset. Classification
  (`fpclassify`, `isfinite`, `isinf`, `isnan`, `isnormal`, `signbit`), sign
  manipulation, rounding, exponent decomposition and exact remainder are
  implemented for `float` and `double`. Transcendental and inexactly-rounded
  functions are absent rather than approximated; see the
  [clause inventory](#c11-library-clause-inventory) for the exact list.
- `strerror` describes every value that `<errno.h>` defines, not just the
  subset the runtime itself can produce.
- §7.21 narrow streams: standard streams, `fopen`, `freopen`, `fclose`, file
  positioning, one byte of `ungetc`, and character, line, and block I/O.
  The Linux text and binary modes both transfer bytes without translation.
  `stderr` starts unbuffered; other streams are line buffered on terminals
  and fully buffered elsewhere. `setvbuf`/`setbuf` configure buffering before
  I/O, and `fflush(NULL)` flushes pending output on all streams. Normal
  `exit` flushes output after running handlers; `quick_exit` and `_Exit` do not.
- All §7.29.3 unformatted wide I/O, including `fwide`, character and line I/O,
  and one wide character of `ungetwc`. Streams are initially unoriented,
  including `stdin`, `stdout`, and `stderr`. The first applicable I/O call or
  explicit `fwide` request fixes orientation until a successful `freopen`.
  Wide streams use the ASCII `C` locale, including embedded null characters
  in files; unrepresentable input or output reports `EILSEQ`.
- §7.21 file operations: `remove`, `rename`, `tmpfile`, and `tmpnam`.
  `tmpfile` uses anonymous or immediately unlinked files under `/tmp`; prefer
  it over `tmpnam`, which generates a name but does not reserve it. If using
  such a name to create a file, use the exclusive `fopen` mode (`"wx"`).
  Mode-only `freopen(NULL, ...)` is not supported.
- `printf` output for `%d`, `%i`, `%u`, `%o`, `%x`, `%X`, `%c`, `%s`, `%lc`,
  `%ls`, `%p`, `%n`, and `%%`, including ordinary flags, widths, precisions,
  and integer length modifiers. `%lc` and `%ls` encode ASCII wide characters
  in the C locale; unrepresentable values give `-1` with `EILSEQ`. For
  `%ls`, the precision bounds the bytes converted, and `snprintf` still
  counts the complete result even if its output buffer is too small.
- Narrow and wide formatted output support `%a`, `%e`, `%f`, `%g` and their
  uppercase forms for `double` (including promoted `float`); `l` has no
  effect and `L` selects `long double`. `wprintf`, `fwprintf`, `swprintf` and
  their `v` forms use the
  same rounding, flags and field layout as `printf`. `swprintf` counts wide
  characters; if the field and terminating null do not fit, it returns `-1`
  with `EOVERFLOW`.
- §7.21.6 formatted input (`scanf`, `fscanf`, `sscanf`, and their `v` forms)
  for `%d`, `%i`, `%u`, `%o`, `%x`, `%X`, `%c`, `%s`, `%[`, `%p`, `%n`,
  and `%%`. Includes field widths, assignment suppression, integer length
  modifiers, and ASCII-only `%lc`, `%ls`, and `%l[`. Stream matching keeps
  the first nonmatching byte unread using one byte of pushback, even on pipes.
  `%p` accepts `0x` (or `0X`) followed by hexadecimal digits, matching the
  bundled `%p` output; use it to read pointers printed within the same run.
  Scansets support ascending byte ranges, parsed left to right; a hyphen
  that cannot form such a range is literal.
- §7.29.2 wide formatted input (`wscanf`, `fwscanf`, `swscanf`, and their
  `v` forms) supports the same conversions as narrow input. Field widths and
  `%n` count wide characters. `%c`, `%s`, and `%[` without `l` encode
  their input with `wcrtomb` in the ASCII C locale; with `l` they copy wide
  characters directly. Scansets interpret ascending wide-character ranges
  the same way as the byte scanner. Stream calls establish wide orientation
  and leave the first nonmatching wide character unread, even on pipes.

An unsupported narrow formatted-output conversion returns `-1` with
`EINVAL`; a result larger than `INT_MAX` fails with `EOVERFLOW`.

Narrow and wide formatted input support `aAeEfFgG` for `float *`, `double *`
(`l`), and `long double *` (`L`). Each rounds directly to the target
precision, including AMD64 extended precision and AArch64/RV64IM binary128. An
incomplete input item such as `1e+` is consumed but makes no assignment.
Malformed directives stop with `EINVAL`; a width larger than
`SIZE_MAX` stops with `EOVERFLOW`. Integer values outside the destination
range stop with `ERANGE` rather than writing the result (C11 does not define
out-of-range assignments). Wide stream decoding and text fields that convert
between byte and wide characters report `EILSEQ` for unrepresentable input.
These stops return the number of assignments
already made, or `EOF` if none (`EILSEQ` follows the ordinary input-failure
rule: `EOF` only before the first completed conversion). The scanner stops
before consuming input for a malformed or unsupported directive. Fixed-width
character fields and wide fields stage input so that a failed field does not
write its destination; staging large fields can fail with `ENOMEM`.

## C11 library clause inventory

This is the per-clause audit of the mandatory library (C11 §7.2–7.31). The
status column uses three values only:

- **implemented** — every function the clause requires is present and exercised.
- **partial** — the listed subset is present; the omitted parts are named.
- **unsupported** — the clause is deliberately absent. No stub is provided.

`<complex.h>` (§7.3), `<tgmath.h>` (§7.25) and `<threads.h>` (§7.26) have no
header at all, so a program that includes them fails at preprocessing rather
than silently binding to something that does not work.

| Clause | Facility | Status | Notes |
| --- | --- | --- | --- |
| §7.2 | `<assert.h>` | implemented | `assert` reports expression, file, line and function; `NDEBUG` disables it. `static_assert` is a language keyword. |
| §7.3 | `<complex.h>` | **unsupported** | No complex type support in the backend and no complex arithmetic library. |
| §7.4 | `<ctype.h>` | implemented | All 14 functions, ASCII `C` locale. Arguments outside `EOF`/`unsigned char` are undefined, as the standard permits. |
| §7.5 | `<errno.h>` | implemented | `errno`, `EDOM`, `EILSEQ`, `ERANGE` plus the 133 Linux generic values. |
| §7.6 | `<fenv.h>` | partial | Full on AMD64 and little-endian AArch64. RV64IM exposes only `FE_TONEAREST` and `FE_ALL_EXCEPT == 0`. `#pragma STDC FENV_ACCESS` is not honoured by the frontend. |
| §7.7 | `<float.h>` | implemented | Per-target `FLT_*`/`DBL_*`/`LDBL_*`. Reported formats are not a code-generation guarantee. |
| §7.8 | `<inttypes.h>` | implemented | `imaxabs`, `strtoimax`, `strtoumax`, `wcstoimax`, `wcstoumax`, all `PRI*`/`SCN*` macros. `imaxdiv` is gated on the struct-value ABI. |
| §7.9 | `<iso646.h>` | implemented | All eleven alternative spellings. |
| §7.10 | `<limits.h>` | implemented | LP64 values; `MB_LEN_MAX == 1`. |
| §7.11 | `<locale.h>` | partial | `setlocale`/`localeconv` accept only `"C"`, `"POSIX"` and `""`. No other locale exists. |
| §7.12 | `<math.h>` | **partial** | See the [§7.12 detail](#712-mathh-detail) below. |
| §7.13 | `<setjmp.h>` | partial | `setjmp`/`longjmp` are in the archive and work for external compilers. Native Cephyr callers get `__CEPHYR_NONLOCAL_JUMPS_UNAVAILABLE` because MIR calls do not model returns-twice. No `sigsetjmp`. |
| §7.14 | `<signal.h>` | implemented | `signal`, `raise`, the six ISO signals, `sig_atomic_t`. No POSIX signal API. |
| §7.15 | `<stdalign.h>` | implemented | `alignas`, `alignof`. |
| §7.16 | `<stdarg.h>` | implemented | Native on SysV AMD64, little-endian AAPCS64 and RV64IM LP64. |
| §7.17 | `<stdatomic.h>` | partial | Integer and object-pointer subset on AMD64 and AArch64. Absent on RV64IM (no A extension). |
| §7.18 | `<stdbool.h>` | implemented | |
| §7.19 | `<stddef.h>` | implemented | `size_t`, `ptrdiff_t`, `wchar_t`, `max_align_t`, `offsetof`, `NULL`. |
| §7.20 | `<stdint.h>` | implemented | Exact/least/fast widths, limits, `*_C` macros, `SIZE_MAX`, `WCHAR_*`, `WINT_*`. |
| §7.21 | `<stdio.h>` | partial | See the [§7.21 detail](#721-stdioh-detail) below. |
| §7.22 | `<stdlib.h>` | implemented | All of §7.22.1–7.22.8. See the [§7.22 note](#722-stdlibh-notes) on `qsort`/`bsearch`. |
| §7.23 | `<stdnoreturn.h>` | implemented | `noreturn`. |
| §7.24 | `<string.h>` | implemented | All 22 functions, plus the POSIX `strnlen` extension. `strcoll`/`strxfrm` are the `C`-locale identity. |
| §7.25 | `<tgmath.h>` | **unsupported** | Requires `<math.h>` and `<complex.h>` coverage that does not exist. |
| §7.26 | `<threads.h>` | **unsupported** | No thread runtime: `errno` is a process global, there is no TLS, and the startup code is single-threaded. Providing `thrd_create` without those would be a stub. |
| §7.27 | `<time.h>` | implemented | `clock`, `mktime`, `time`, `timespec_get`, `asctime`, `ctime`, `gmtime`, `localtime`, `strftime`. `difftime` is gated on native scalar FP. Local time is UTC; no `TZ` database. |
| §7.28 | `<uchar.h>` | implemented | `mbrtoc16`, `c16rtomb`, `mbrtoc32`, `c32rtomb` over the single-byte `C` locale. |
| §7.29 | `<wchar.h>` | partial | All of §7.29.2–7.29.6 is implemented. `wcstold` is gated on the `long double` return ABI; the `v` wide `printf`/`scanf` forms are declared only for callers whose `va_list` ABI is supported. |
| §7.30 | `<wctype.h>` | implemented | All classification, `wctype`/`iswctype`, `towlower`/`towupper`, `wctrans`/`towctrans` in the `C` locale. |
| §7.31 | Future library directions | not applicable | Reserves names only; no functions are required. |

### §7.12 `<math.h>` detail

Implemented for both `float` and `double` (the `f` suffix names are listed
separately where they exist). Every one of these is exact in IEEE-754: it
rearranges sign/exponent/mantissa bits or performs integer arithmetic on the
significand, so no approximation and no double rounding is involved.

| Group | Functions |
| --- | --- |
| Classification (§7.12.3.1) | `fpclassify`, `isfinite`, `isinf`, `isnan`, `isnormal`, `signbit` |
| Constants (§7.12.3) | `HUGE_VAL`, `HUGE_VALF`, `INFINITY`, `NAN`, `FP_*`, `FP_ILOGB0`, `FP_ILOGBNAN`, `math_errhandling` |
| Absolute value and sign (§7.12.7) | `fabs`, `fabsf`, `copysign`, `copysignf` |
| Maximum, minimum, positive difference (§7.12.12) | `fmax`, `fmaxf`, `fmin`, `fminf`, `fdim`, `fdimf` |
| Rounding (§7.12.9) | `trunc`, `truncf`, `floor`, `floorf`, `ceil`, `ceilf`, `round`, `roundf`, `rint`, `rintf`, `nearbyint`, `nearbyintf`, `lround`, `lroundf`, `llround`, `llroundf`, `lrint`, `lrintf`, `llrint`, `llrintf` |
| Exponent manipulation (§7.12.6) | `frexp`, `frexpf`, `ldexp`, `ldexpf`, `scalbn`, `scalbnf`, `ilogb`, `ilogbf`, `logb`, `logbf` |
| Remainder and next value (§7.12.12) | `fmod`, `fmodf`, `modf`, `modff`, `nextafter`, `nextafterf` |

`rint`, `nearbyint`, `lrint` and `llrint` honour the current rounding direction
through `fegetround()` on targets that have more than one. `lround`/`llround`
raise `FE_INVALID` and set `EDOM` on overflow. `scalbn` sets `ERANGE` on
overflow or underflow to zero. `fmod(x, 0)` and `fmod(inf, y)` raise
`FE_INVALID` and set `EDOM`.

**Unsupported in §7.12** (no declaration is provided, so use is a compile-time
error rather than a wrong answer):

- Inexactly-rounded algebraic functions: `sqrt`, `cbrt`, `hypot`, `pow`, `fma`,
  `remainder`, `remquo`, `nan`, `nanf`, `nanl`.
- All transcendental functions: `exp*`, `exp2*`, `expm1*`, `log*`, `log2*`,
  `log10*`, `log1p*`, `logb`-family `scalbln*`, `sin*`, `cos*`, `tan*`,
  `asin*`, `acos*`, `atan*`, `atan2*`, `sinh*`, `cosh*`, `tanh*`, `asinh*`,
  `acosh*`, `atanh*`, `erf*`, `erfc*`, `tgamma*`, `lgamma*`.
- Every `long double` entry point (`fabsl`, `sqrtl`, `isnan` on a `long double`
  operand, ...). `_Generic` classification of a `long double` operand falls back
  to the `double` classifier, which is only correct when the value is
  representable as a `double`.
- `fma` and the `FP_FAST_FMA*` macros.

Under Cephyr, `HUGE_VAL`, `INFINITY` and `NAN` expand to calls on library
functions rather than to constant expressions, because the frontend rejects
out-of-range floating constants. External compilers get the standard constant
forms. `math_errhandling` is `MATH_ERRNO | MATH_ERREXCEPT`.

### §7.21 `<stdio.h>` detail

Implemented: `remove`, `rename`, `tmpfile`, `tmpnam`; `fopen`, `freopen`,
`fclose`, `fflush`, `setbuf`, `setvbuf`; `fprintf`, `fscanf`, `printf`,
`scanf`, `snprintf`, `sprintf`, `sscanf`; `fgetc`, `fgets`, `fputc`, `fputs`,
`getc`, `getchar`, `putc`, `putchar`, `puts`, `ungetc`; `fread`, `fwrite`;
`fgetpos`, `fseek`, `fsetpos`, `ftell`, `rewind`; `clearerr`, `feof`, `ferror`,
`perror`.

Omitted:

- `vfprintf`, `vprintf`, `vsprintf`, `vsnprintf`, `vscanf`, `vfscanf`,
  `vsscanf` are compiled into the archive but declared only when the caller's
  `va_list` ABI is supported. Native Cephyr callers see
  `__CEPHYR_VARIADIC_IO_UNAVAILABLE` instead of an incompatible prototype.
- `gets` is correctly absent: C11 removed it.

Narrow and wide floating output accept `L` for `aAeEfFgG` without
narrowing to `double`. The bundled runtime decodes padded x87 on AMD64 and
binary128 on AArch64 and RV64IM. This is a runtime feature, not a change to
which native Cephyr call sequences the compiler can emit.

### §7.22 `<stdlib.h>` notes

`qsort` is an in-place heapsort. It is **not stable**: equal elements may be
reordered. C11 §7.22.5 does not require stability, so this is conforming, but
code that depends on the relative order of equal keys must add a tie-break to
its comparison function. `bsearch` requires the array to be sorted with a
comparison function consistent with the one passed to `qsort`; when several
elements compare equal it returns an unspecified one of them.

`div`, `ldiv`, `lldiv` and `imaxdiv` return aggregates by value and are
therefore gated on the target's struct-value ABI
(`__CEPHYR_STRUCT_VALUE_API_UNAVAILABLE`).

## Remaining C11 conformance blockers

This inventory is not a conformance claim. In particular:

| Clauses | Known blockers |
| --- | --- |
| §4¶6, §§5.2.4.2.2, 7.7, 7.16 | The bundled tree contains all nine freestanding headers. Native `<stdarg.h>` supports promoted integer, pointer and `double` arguments on SysV AMD64, little-endian AAPCS64 and RV64IM LP64. AMD64 supports `long double` scalar arithmetic, fixed parameters, and return values. RV64IM binary32/binary64 arithmetic and conversions use compiler-runtime helpers. `<float.h>` ABI format limits do not imply native compiler support. |
| §5.1.2.2, §7.22.4 | The Linux CRT supports ordinary hosted `main` and normal termination; it is not a general platform CRT. `system` invokes `/bin/sh` if available. See [startup details](RUNTIME.md). |
| §§7.3, 7.25 | No complex arithmetic library and no type-generic math. |
| §7.12 | `<math.h>` provides only the exactly-representable subset; every transcendental and inexactly-rounded function is unsupported. See the [clause inventory](#c11-library-clause-inventory). |
| §§7.8, 7.22 | APIs returning `imaxdiv_t`, `div_t`, `ldiv_t`, and `lldiv_t` by value are also exposed to native Cephyr callers on bundled RV64IM LP64. Other Cephyr targets lack the required aggregate ABI. The runtime implements `strtold` and `wcstold`; direct calls require a compiler that supports the target's `long double` return ABI. |
| §7.13 | The runtime contains `setjmp` and `longjmp`, but Cephyr still lacks the returns-twice call semantics required to expose these to native callers. |
| §7.17 | [Atomics](../docs/C11_ATOMICS.md) are available as an integer and object-pointer subset on Linux AMD64 and AArch64. |
| §7.26 | Threads are outside the advertised C11 conditional feature set: there is no thread runtime, no TLS, and `errno` is a process global. |
| §§7.21.6, 7.29.2 | The runtime supports narrow and wide `long double` conversions for ABI-compatible callers. Native Cephyr calls still depend on the target's variadic ABI, including the AMD64 unnamed-argument gap. Wide `v` interfaces are declared for external callers and native AMD64 and RV64IM LP64 callers; AAPCS64 would require passing its `va_list` structure by value. |

## Variadic ABI boundary

The library sources are compiled by the external target compiler, whose target
variadic ABI is trusted. Cephyr-generated calls are a separate capability.
When the driver defines `__CEPHYR_HAS_VARIADIC_CALLS`, Cephyr's `stdio.h`
declares the non-`v` formatted input and output functions for direct calls with
supported integer, pointer and promoted floating arguments. Without that macro it defines
`__CEPHYR_VARIADIC_IO_UNAVAILABLE` instead. The ability to make direct
variadic calls does not itself imply support for variadic definitions,
`va_list`, or the `v` forms.

Cephyr supports fundamental alignment, `max_align_t`, and `offsetof`. The
bundled RV64IM LP64 target exposes `div`, `ldiv`, `lldiv`, and `imaxdiv` to
native callers. On targets without the required ABI, the library headers
define `__CEPHYR_STRUCT_VALUE_API_UNAVAILABLE` instead of substituting
ABI-incompatible declarations. External target compilation receives the
standard declarations.
`assert` reports the expression, file, line, and enclosing function before
calling `abort`.

The Cephyr profile defines `__CEPHYR_DIFFTIME_UNAVAILABLE` on targets without
native scalar floating-point calls. It defines `__CEPHYR_NONLOCAL_JUMPS_UNAVAILABLE`
on all targets because ordinary native MIR calls do not model returns-twice
semantics. External compilation sees both `difftime` and the returns-twice
`setjmp` declaration.

Run `sh tests/run.sh /path/to/build-dir` with GNU target compilers and `ar`
to statically link and test the packaged library without host headers or libc.
It checks the stream lifecycle, buffering, file operations, pipe behavior,
locale, allocation, startup environment, termination, calendar and clock
operations, restartable conversions, floating text conversion, formatted input,
unformatted wide streams, wide strings, signal delivery, and nonlocal jumps
(including register restoration).
It runs on matching Linux hardware or with a
user-mode QEMU on `PATH`. Emulator paths can also be provided via
`CEPHYR_TEST_QEMU_AMD64`, `CEPHYR_TEST_QEMU_AARCH64`, and `CEPHYR_TEST_QEMU`
(RV64). If a target cannot run, the suite still builds and statically links it.

`tests/headers-cephyr.c` checks the Cephyr header profile.
`tests/variadic-cephyr.c` exercises direct `snprintf` and `sscanf` calls spanning
argument registers and the stack, plus `%lc` and `%ls` buffer and stream output.
`tests/time-multibyte-cephyr.c` exercises
the scalar and pointer APIs, including `difftime` where the native ABI supports
it, wide stream positioning and round trips, wide string comparison, and wide
integer conversion. The wide portions construct `wchar_t` arrays using
ordinary execution-set codes, so they do not depend on frontend support for
wide literals. Run target binaries on matching Linux hardware or under an emulator.

`python3 ../tests/test_cephyr_c11_signals.py --cephyr /path/to/cephyr` builds
Cephyr-generated signal callers and checks delivery, disposition replacement,
external delivery, and `abort`. Pass `--qemu-aarch64` and `--qemu` for the cross
targets, or `--external-dir /path/to/build-dir` to test binaries built by
`tests/run.sh` as well.

`python3 ../tests/test_cephyr_c11_strtofp.py --cephyr /path/to/cephyr` checks
floating text conversion from native AMD64 and AArch64 callers and checks
declaration gating for RV64IM. Pass `--qemu-aarch64` and `--qemu` for the cross
targets. The external-compiler suite tests the actual conversions on RV64IM.

`python3 ../tests/test_cephyr_libc_gaps.py --cephyr /path/to/cephyr` builds the
runtime with `build.sh`, compiles a Cephyr program against that fresh archive,
runs it, and compares 114 results against values computed in the test. It covers
the §7.12 exact-operations subset (classification, rounding, decomposition,
`fmod`, `nextafter`), the `strerror` text for every value `<errno.h>` defines,
and the `float`/`double` split of the classification macros. Pass
`--libc-dir /path/to/build-dir` to reuse an existing `build.sh` output.
