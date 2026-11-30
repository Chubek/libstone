#!/usr/bin/env python3
"""Exercise the C11 library facilities added to close audit gaps.

Builds the Cephyr libc with stdlib/build.sh, compiles a Cephyr program against
that archive, runs it, and compares every result with a value computed here.

The program under test is generated from the case table below so that the C
expression and its Python oracle cannot drift apart.
"""

import argparse
import math
import os
from pathlib import Path
import platform
import struct
import subprocess
import sys
import tempfile


# --- IEEE-754 helpers -------------------------------------------------------

SIGN64 = 1 << 63
SIGN32 = 1 << 31


def dbits(value):
    return struct.unpack("<Q", struct.pack("<d", value))[0]


def dfrom(bits):
    return struct.unpack("<d", struct.pack("<Q", bits))[0]


def fbits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def ffrom(bits):
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def nextafter_d(x, y):
    if math.isnan(x):
        return x
    if math.isnan(y):
        return y
    ux, uy = dbits(x), dbits(y)
    if ux == uy:
        return y
    if x == 0.0:
        return dfrom((uy & SIGN64) | 1)
    if (ux ^ uy) & SIGN64:
        return dfrom(ux - 1)
    return dfrom(ux + 1 if ux < uy else ux - 1)


def nextafter_f(x, y):
    if math.isnan(x):
        return x
    if math.isnan(y):
        return y
    ux, uy = fbits(x), fbits(y)
    if ux == uy:
        return y
    if x == 0.0:
        return ffrom((uy & SIGN32) | 1)
    if (ux ^ uy) & SIGN32:
        return ffrom(ux - 1)
    return ffrom(ux + 1 if ux < uy else ux - 1)


def round_half_away(value):
    """C round(): half away from zero."""
    return math.copysign(math.floor(abs(value) + 0.5), value)


def round_half_even(value):
    """C rint()/nearbyint() in the default FE_TONEAREST mode."""
    return float(round(value))


INF = float("inf")
NAN = float("nan")
TINY = 5e-324  # smallest positive binary64 subnormal


# --- Case tables ------------------------------------------------------------

# (label, C expression, Python oracle)
DOUBLE_CASES = [
    ("fabs(-1.5)", "fabs(-1.5)", abs(-1.5)),
    ("fabs(-0.0)", "fabs(-0.0)", 0.0),
    ("copysign(3.0,-1.0)", "copysign(3.0, -1.0)", math.copysign(3.0, -1.0)),
    ("copysign(-3.0,1.0)", "copysign(-3.0, 1.0)", math.copysign(-3.0, 1.0)),
    ("fmax(1.0,2.0)", "fmax(1.0, 2.0)", 2.0),
    ("fmax(-0.0,0.0)", "fmax(-0.0, 0.0)", 0.0),
    ("fmin(-0.0,0.0)", "fmin(-0.0, 0.0)", -0.0),
    ("fmax(NAN,5.0)", "fmax(__cephyr_math_nan(), 5.0)", 5.0),
    ("fmin(NAN,5.0)", "fmin(__cephyr_math_nan(), 5.0)", 5.0),
    ("fdim(3.0,1.0)", "fdim(3.0, 1.0)", 2.0),
    ("fdim(1.0,3.0)", "fdim(1.0, 3.0)", 0.0),
    ("trunc(2.7)", "trunc(2.7)", 2.0),
    ("trunc(-2.7)", "trunc(-2.7)", -2.0),
    ("trunc(1e300)", "trunc(1e300)", 1e300),
    ("floor(2.7)", "floor(2.7)", 2.0),
    ("floor(-2.7)", "floor(-2.7)", -3.0),
    ("floor(-0.5)", "floor(-0.5)", -1.0),
    ("ceil(2.1)", "ceil(2.1)", 3.0),
    ("ceil(-2.1)", "ceil(-2.1)", -2.0),
    ("ceil(-0.5)", "ceil(-0.5)", -0.0),
    ("round(2.5)", "round(2.5)", 3.0),
    ("round(-2.5)", "round(-2.5)", -3.0),
    ("round(2.4)", "round(2.4)", 2.0),
    ("round(-0.4)", "round(-0.4)", -0.0),
    ("rint(2.5)", "rint(2.5)", 2.0),
    ("rint(3.5)", "rint(3.5)", 4.0),
    ("rint(-2.5)", "rint(-2.5)", -2.0),
    ("nearbyint(0.5)", "nearbyint(0.5)", 0.0),
    ("frexp(6.0).m", "cephyr_frexp_m", 0.75),
    ("ldexp(0.75,3)", "ldexp(0.75, 3)", 6.0),
    ("scalbn(1.0,-1074)", "scalbn(1.0, -1074)", TINY),
    ("scalbn(1.0,1024)", "scalbn(1.0, 1024)", INF),
    ("logb(8.0)", "logb(8.0)", 3.0),
    ("logb(0.5)", "logb(0.5)", -1.0),
    ("modf(3.75).frac", "cephyr_modf_frac", 0.75),
    ("modf(3.75).int", "cephyr_modf_int", 3.0),
    ("modf(-3.75).frac", "cephyr_modf_frac_neg", -0.75),
    ("modf(-3.75).int", "cephyr_modf_int_neg", -3.0),
    ("nextafter(1.0,2.0)", "nextafter(1.0, 2.0)", nextafter_d(1.0, 2.0)),
    ("nextafter(1.0,0.0)", "nextafter(1.0, 0.0)", nextafter_d(1.0, 0.0)),
    ("nextafter(0.0,1.0)", "nextafter(0.0, 1.0)", nextafter_d(0.0, 1.0)),
    ("nextafter(-0.0,-1.0)", "nextafter(-0.0, -1.0)", nextafter_d(-0.0, -1.0)),
    ("fmod(5.5,2.0)", "fmod(5.5, 2.0)", math.fmod(5.5, 2.0)),
    ("fmod(-5.5,2.0)", "fmod(-5.5, 2.0)", math.fmod(-5.5, 2.0)),
    ("fmod(7.0,7.0)", "fmod(7.0, 7.0)", 0.0),
    ("fmod(1e300,3.0)", "fmod(1e300, 3.0)", math.fmod(1e300, 3.0)),
    ("fmod(1e-300,7.0)", "fmod(1e-300, 7.0)", math.fmod(1e-300, 7.0)),
    ("fmod(3.0,1e300)", "fmod(3.0, 1e300)", 3.0),
]

FLOAT_CASES = [
    ("fabsf(-1.5f)", "fabsf(-1.5f)", abs(-1.5)),
    ("copysignf(3.0f,-1.0f)", "copysignf(3.0f, -1.0f)", math.copysign(3.0, -1.0)),
    ("fmaxf(1.0f,2.0f)", "fmaxf(1.0f, 2.0f)", 2.0),
    ("fminf(1.0f,2.0f)", "fminf(1.0f, 2.0f)", 1.0),
    ("fdimf(3.0f,1.0f)", "fdimf(3.0f, 1.0f)", 2.0),
    ("truncf(-2.7f)", "truncf(-2.7f)", -2.0),
    ("floorf(-2.7f)", "floorf(-2.7f)", -3.0),
    ("ceilf(2.1f)", "ceilf(2.1f)", 3.0),
    ("roundf(2.5f)", "roundf(2.5f)", 3.0),
    ("rintf(2.5f)", "rintf(2.5f)", 2.0),
    ("frexpf(6.0f).m", "cephyr_frexpf_m", 0.75),
    ("ldexpf(0.75f,3)", "ldexpf(0.75f, 3)", 6.0),
    ("scalbnf(1.0f,-149)", "scalbnf(1.0f, -149)", 1.401298464324817e-45),
    ("logbf(8.0f)", "logbf(8.0f)", 3.0),
    ("modff(3.75f).frac", "cephyr_modff_frac", 0.75),
    ("modff(3.75f).int", "cephyr_modff_int", 3.0),
    ("nextafterf(1.0f,2.0f)", "nextafterf(1.0f, 2.0f)", nextafter_f(1.0, 2.0)),
    ("nextafterf(1.0f,0.0f)", "nextafterf(1.0f, 0.0f)", nextafter_f(1.0, 0.0)),
    ("fmodf(5.5f,2.0f)", "fmodf(5.5f, 2.0f)", math.fmod(5.5, 2.0)),
]

INT_CASES = [
    ("lround(2.5)", "lround(2.5)", 3),
    ("lround(-2.5)", "lround(-2.5)", -3),
    ("llround(2.5)", "llround(2.5)", 3),
    ("llround(-2.5)", "llround(-2.5)", -3),
    ("lrint(2.5)", "lrint(2.5)", 2),
    ("lrint(3.5)", "lrint(3.5)", 4),
    ("llrint(3.5)", "llrint(3.5)", 4),
    ("lroundf(2.5f)", "lroundf(2.5f)", 3),
    ("llroundf(-2.5f)", "llroundf(-2.5f)", -3),
    ("lrintf(2.5f)", "lrintf(2.5f)", 2),
    ("llrintf(3.5f)", "llrintf(3.5f)", 4),
    ("ilogb(1.0)", "ilogb(1.0)", 0),
    ("ilogb(6.0)", "ilogb(6.0)", 2),
    ("ilogb(0.5)", "ilogb(0.5)", -1),
    ("ilogb(5e-324)", "ilogb(5e-324)", -1074),
    ("ilogb(0.0)", "ilogb(0.0)", -2147483647 - 1),
    ("ilogbf(8.0f)", "ilogbf(8.0f)", 3),
    ("fpclassify(0.0)", "fpclassify(0.0)", 2),
    ("fpclassify(5e-324)", "fpclassify(5e-324)", 3),
    ("fpclassify(1.0)", "fpclassify(1.0)", 4),
    ("fpclassify(INFINITY)", "fpclassify(INFINITY)", 1),
    ("fpclassify(NAN)", "fpclassify(NAN)", 0),
    ("fpclassify(1e-45f)", "fpclassify(1e-45f)", 3),
    ("signbit(-0.0)", "signbit(-0.0)", 1),
    ("signbit(0.0)", "signbit(0.0)", 0),
    ("isnan(NAN)", "isnan(NAN)", 1),
    ("isnan(0.0)", "isnan(0.0)", 0),
    ("isinf(INFINITY)", "isinf(INFINITY)", 1),
    ("isfinite(1.0)", "isfinite(1.0)", 1),
    ("isnormal(5e-324)", "isnormal(5e-324)", 0),
    ("isnormal(1.0)", "isnormal(1.0)", 1),
    ("isnan(0.0f)", "isnan(0.0f)", 0),
    ("isinf(-INFINITY)", "isinf(-INFINITY)", 1),
    ("frexp(6.0).e", "cephyr_frexp_e", 3),
    ("frexp(5e-324).e", "cephyr_frexp_e_tiny", -1073),
    ("frexpf(6.0f).e", "cephyr_frexpf_e", 3),
]

STRING_CASES = [
    ("strerror(0)", "strerror(0)", "No error"),
    ("strerror(ENOENT)", "strerror(ENOENT)", "No such file or directory"),
    ("strerror(ERANGE)", "strerror(ERANGE)", "Numerical result out of range"),
    ("strerror(EILSEQ)", "strerror(EILSEQ)",
     "Invalid or incomplete multibyte or wide character"),
    ("strerror(ENOTBLK)", "strerror(ENOTBLK)", "Block device required"),
    ("strerror(EDEADLK)", "strerror(EDEADLK)", "Resource deadlock avoided"),
    ("strerror(ECANCELED)", "strerror(ECANCELED)", "Operation canceled"),
    ("strerror(EHWPOISON)", "strerror(EHWPOISON)",
     "Memory page has hardware error"),
    ("strerror(-1)", "strerror(-1)", "Unknown error"),
    ("strerror(1000)", "strerror(1000)", "Unknown error"),
]


def build_source():
    lines = [
        '#include <errno.h>',
        '#include <limits.h>',
        '#include <math.h>',
        '#include <stdint.h>',
        '#include <stdio.h>',
        '#include <string.h>',
        '',
        'static void out_double(const char *name, double value)',
        '{',
        '    uint64_t bits;',
        '    memcpy(&bits, &value, sizeof bits);',
        '    printf("D %s %016lx\\n", name, (unsigned long)bits);',
        '}',
        '',
        'static void out_float(const char *name, float value)',
        '{',
        '    uint32_t bits;',
        '    memcpy(&bits, &value, sizeof bits);',
        '    printf("F %s %08lx\\n", name, (unsigned long)bits);',
        '}',
        '',
        'static void out_long(const char *name, long value)',
        '{',
        '    printf("L %s %ld\\n", name, value);',
        '}',
        '',
        'static void out_llong(const char *name, long long value)',
        '{',
        '    printf("Q %s %lld\\n", name, value);',
        '}',
        '',
        'static void out_int(const char *name, int value)',
        '{',
        '    printf("I %s %d\\n", name, value);',
        '}',
        '',
        'static void out_text(const char *name, const char *value)',
        '{',
        '    printf("S %s %s\\n", name, value);',
        '}',
        '',
        'static double cephyr_frexp_m;',
        'static int cephyr_frexp_e;',
        'static int cephyr_frexp_e_tiny;',
        'static float cephyr_frexpf_m;',
        'static int cephyr_frexpf_e;',
        'static double cephyr_modf_frac;',
        'static double cephyr_modf_int;',
        'static double cephyr_modf_frac_neg;',
        'static double cephyr_modf_int_neg;',
        'static float cephyr_modff_frac;',
        'static float cephyr_modff_int;',
        '',
        'int main(void)',
        '{',
        '    double whole;',
        '    float wholef;',
        '',
        '    cephyr_frexp_m = frexp(6.0, &cephyr_frexp_e);',
        '    (void)frexp(5e-324, &cephyr_frexp_e_tiny);',
        '    cephyr_frexpf_m = frexpf(6.0f, &cephyr_frexpf_e);',
        '    cephyr_modf_frac = modf(3.75, &cephyr_modf_int);',
        '    cephyr_modf_frac_neg = modf(-3.75, &cephyr_modf_int_neg);',
        '    cephyr_modff_frac = modff(3.75f, &cephyr_modff_int);',
        '    (void)whole;',
        '    (void)wholef;',
        '',
    ]
    for label, expression, _ in DOUBLE_CASES:
        lines.append(f'    out_double("{label}", {expression});')
    lines.append('')
    for label, expression, _ in FLOAT_CASES:
        lines.append(f'    out_float("{label}", {expression});')
    lines.append('')
    for label, expression, _ in INT_CASES:
        # The oracle decides the width; emit through the widest matching sink.
        if label.startswith(("lround", "llround", "lrint", "llrint")):
            sink = "out_llong" if label.startswith(("ll",)) else "out_long"
        else:
            sink = "out_int"
        lines.append(f'    {sink}("{label}", {expression});')
    lines.append('')
    for label, expression, _ in STRING_CASES:
        lines.append(f'    out_text("{label}", {expression});')
    lines.append('')
    lines.append('    /* Every errno value the header defines must be described. */')
    lines.append('    {')
    lines.append('        int value;')
    lines.append('        int missing = 0;')
    lines.append('        for (value = 0; value <= EHWPOISON; ++value) {')
    lines.append('            const char *text = strerror(value);')
    lines.append('            /* 41 and 58 are unused in the Linux generic numbering')
    lines.append('               and <errno.h> defines no name for either. */')
    lines.append('            if (value == 41 || value == 58)')
    lines.append('                continue;')
    lines.append('            if (text == NULL || *text == 0 ||')
    lines.append('                strcmp(text, "Unknown error") == 0)')
    lines.append('                ++missing;')
    lines.append('        }')
    lines.append('        out_int("strerror.coverage", missing);')
    lines.append('    }')
    lines.append('    return 0;')
    lines.append('}')
    lines.append('')
    return "\n".join(lines)


def expected_results():
    expected = {}
    for label, _, value in DOUBLE_CASES:
        expected[label] = ("D", f"{dbits(value):016x}")
    for label, _, value in FLOAT_CASES:
        expected[label] = ("F", f"{fbits(value):08x}")
    for label, _, value in INT_CASES:
        if label.startswith("ll"):
            expected[label] = ("Q", str(value))
        elif label.startswith("l"):
            expected[label] = ("L", str(value))
        else:
            expected[label] = ("I", str(value))
    for label, _, value in STRING_CASES:
        expected[label] = ("S", value)
    expected["strerror.coverage"] = ("I", "0")
    return expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cephyr", type=Path, required=True)
    parser.add_argument("--libc-dir", type=Path,
                        help="reuse an existing stdlib/build.sh output directory")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    if platform.machine().lower() not in {"x86_64", "amd64"}:
        print("skipped: this test exercises the native AMD64 target only")
        return 0

    stdlib = Path(__file__).resolve().parents[1] / "stdlib"
    if not (stdlib / "build.sh").is_file():
        print(f"skipped: {stdlib}/build.sh not found")
        return 0

    with tempfile.TemporaryDirectory(prefix="cephyr-libc-gaps-") as directory:
        work = Path(directory)
        env = {**os.environ, "LC_ALL": "C",
               "XDG_CACHE_HOME": str(work / "cache")}
        env.pop("CEPHYR_CONFIG", None)

        libc_dir = args.libc_dir
        if libc_dir is None:
            libc_dir = work / "libc"
            # Match the flags cmake/NativePackages.cmake uses for the packaged
            # runtime: the Cephyr linker does not provide a GOT.
            build_env = {**env, "CEPHYR_LIBC_CFLAGS": "-fno-pic -fno-pie"}
            build = subprocess.run(["/bin/sh", str(stdlib / "build.sh"),
                                    str(libc_dir)],
                                   cwd=stdlib, env=build_env, capture_output=True,
                                   text=True)
            if build.returncode != 0:
                sys.stderr.write(build.stdout + build.stderr)
                raise SystemExit(f"stdlib/build.sh failed ({build.returncode})")

        source = work / "gaps.c"
        source.write_text(build_source(), encoding="utf-8")
        executable = work / "gaps"
        compile_command = [
            str(args.cephyr.resolve()), "-std=c11", "--stdlib=none",
            "-I", str(stdlib / "include"),
            # The driver supports direct variadic calls; the header gates the
            # printf declarations on this macro.
            "-D__CEPHYR_HAS_VARIADIC_CALLS",
            str(source),
            str(libc_dir / "crt0.o"),
            str(libc_dir / "libc.a"),
            "-o", str(executable),
        ]
        if args.verbose:
            print(" ".join(compile_command))
        compiled = subprocess.run(compile_command, cwd=work, env=env,
                                  capture_output=True, text=True)
        if compiled.returncode != 0:
            sys.stderr.write(compiled.stdout + compiled.stderr)
            raise SystemExit(f"compiling the probe failed ({compiled.returncode})")

        run = subprocess.run([str(executable)], cwd=work, env=env,
                             capture_output=True, text=True, timeout=60)
        if run.returncode != 0:
            sys.stderr.write(run.stdout + run.stderr)
            raise SystemExit(f"the probe exited with {run.returncode}")

        observed = {}
        for line in run.stdout.splitlines():
            parts = line.split(" ", 2)
            if len(parts) != 3:
                raise SystemExit(f"unparseable output line: {line!r}")
            observed[parts[1]] = (parts[0], parts[2])

        expected = expected_results()
        failures = []
        for label, want in expected.items():
            got = observed.get(label)
            if got != want:
                failures.append(f"{label}: expected {want} but got {got}")
        for label in observed:
            if label not in expected:
                failures.append(f"{label}: unexpected result {observed[label]}")

        if failures:
            raise SystemExit("libc gap check failed:\n  " + "\n  ".join(failures))

        print(f"{len(expected)} checks passed "
              f"({len(DOUBLE_CASES)} double, {len(FLOAT_CASES)} float, "
              f"{len(INT_CASES)} integer, {len(STRING_CASES)} strerror)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
