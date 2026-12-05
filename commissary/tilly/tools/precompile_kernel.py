#!/usr/bin/env python3
"""Build a restricted Tilly Domainlet helper from a reviewed Millstone kernel."""

import argparse
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile

ABI = "stdin-bytes-stdout-u32-v1"
STANDARDS = ["c89", "c99", "c11"]
LIMIT = 1 << 20
PILOT = "adler32"
WRAPPER = r"""
#include <inttypes.h>
#include <stdio.h>

#define MULIB_IMPL_ADLER32
#include "kernel.h"

int main(void)
{
    unsigned char bytes[4096];
    uint32_t sum = UINT32_C(1);
    size_t remaining = @LIMIT@;
    for (;;) {
        /* Look ahead by one byte so an oversized stream need not close first. */
        size_t request = remaining < sizeof bytes ? remaining + 1 : sizeof bytes;
        size_t count = fread(bytes, 1, request, stdin);
        if (count == 0) break;
        if (count > remaining) {
            fputs("kernel input exceeds limit\n", stderr);
            return 65;
        }
        remaining -= count;
        sum = mulib_adler32_update(sum, bytes, count);
    }
    if (ferror(stdin)) return 74;
    if (printf("%" PRIu32 "\n", sum) < 0 || fflush(stdout) == EOF) return 74;
    return 0;
}
""".replace("@LIMIT@", str(LIMIT))


def descriptor(path):
    try:
        with path.open(encoding="utf-8") as file:
            data = json.load(file)
    except ValueError as error:
        raise ValueError(f"{path}: {error}") from error
    if not isinstance(data, dict):
        raise ValueError(f"{path}: expected an object")
    return data


def verify_contract(target_path, paradigm_path):
    target = descriptor(target_path)
    paradigm = descriptor(paradigm_path)
    schema = target.get("schema")
    if (target.get("id") != "Tilly" or type(schema) is not int or schema != 1
            or target.get("kind") != "native-bridge" or target.get("paradigm") != "Kernel"
            or target.get("semantic_profiles") != ["kernel-aot"]):
        raise ValueError(f"{target_path}: unexpected Tilly native bridge descriptor")
    if paradigm.get("id") != "Kernel":
        raise ValueError(f"{paradigm_path}: expected the Kernel paradigm")
    for path, section, standard_key, profile_key, profile_id in (
        (target_path, target.get("native_pipeline"), "source_standard", "id", "kernel-aot"),
        (paradigm_path, paradigm.get("kernel_profile"), "c_standards", "specification", "ISO/IEC 9899"),
    ):
        if (not isinstance(section, dict) or section.get(standard_key) != STANDARDS
                or section.get("interface_format") != ABI
                or section.get("runtime_form") != "Domainlet" or section.get(profile_key) != profile_id):
            raise ValueError(f"{path}: descriptor disagrees with the helper ABI or C profile")


def run(stage, argv):
    try:
        subprocess.run(argv, check=True, timeout=90,
                       stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
    except (OSError, subprocess.SubprocessError) as error:
        raise ValueError(f"{stage} failed: {error}") from error


def verify_output(output, protected):
    try:
        existing = output.lstat()
    except FileNotFoundError:
        return
    if not stat.S_ISREG(existing.st_mode):
        raise ValueError(f"output must be a regular file, not a symlink or other file type: {output}")
    for path, info in protected:
        if os.path.samestat(existing, info):
            raise ValueError(f"output would replace an AOT input: {path}")


def verify_artifact(path, stage, *, executable=False):
    try:
        info = path.lstat()
    except FileNotFoundError:
        raise ValueError(f"{stage} did not produce {path.name}") from None
    if not stat.S_ISREG(info.st_mode) or info.st_size == 0:
        raise ValueError(f"{stage} did not produce a nonempty regular file: {path.name}")
    if executable and not os.access(path, os.X_OK):
        raise ValueError(f"{stage} did not produce an executable: {path.name}")


def precompile(args):
    root = args.repo_root.resolve(strict=True)
    targets = root / "cornerstone/Amalgam8/targets"
    target = targets / "Tilly.t"
    paradigm = targets / "ti/Kernel.ti"
    verify_contract(target, paradigm)
    kernels = (root / "millstone/kernels").resolve(strict=True)
    if root not in kernels.parents or not kernels.is_dir():
        raise ValueError(f"expected a Millstone kernel directory inside the checkout: {kernels}")
    header = kernels / f"mulib-{args.kernel}.h"
    if header.is_symlink() or not header.is_file():
        raise ValueError(f"expected a regular kernel header: {header}")
    driver = args.amalgam8.resolve(strict=True)
    if not driver.is_file() or not os.access(driver, os.X_OK):
        raise ValueError(f"Amalgam8 must be an executable regular file: {driver}")
    compiler = shutil.which(args.cc)
    if compiler is None or not Path(compiler).is_file():
        raise ValueError(f"--cc must name a single executable compiler (no flags): {args.cc!r}")
    # Keep the compiler's invocation name (e.g. clang) when it is a symlink.
    compiler = Path(compiler).absolute()
    directory, name = os.path.split(args.output)
    if name in ("", ".", ".."):
        raise ValueError("--output must name a file")
    parent = Path(directory).resolve(strict=True)
    if not parent.is_dir():
        raise ValueError(f"output parent must be an existing directory: {parent}")
    if (parent == root or root in parent.parents) and "build" not in parent.relative_to(root).parts:
        raise ValueError("choose an output outside the checkout or under a build directory")
    output = parent / name
    inputs = (header, driver, compiler, target, paradigm, Path(__file__))
    protected = [(path, path.stat()) for path in inputs]
    verify_output(output, protected)

    with tempfile.TemporaryDirectory(prefix=".tilly-kernel-", dir=parent) as tmp:
        tmp = Path(tmp)
        bundled = tmp / "kernel.h"
        run("Amalgam8 amalgamation", [driver, "amalgamate", "-I", kernels, "-o", bundled, header])
        verify_artifact(bundled, "Amalgam8 amalgamation")
        source = tmp / "wrapper.c"
        source.write_text(WRAPPER, encoding="utf-8")
        artifact = tmp / "helper"
        run("C compilation", [compiler, "-std=c11", "-pedantic-errors", "-O2", "-static",
                              source, "-o", artifact])
        verify_artifact(artifact, "C compilation", executable=True)
        verify_output(output, protected)
        os.replace(artifact, output)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--amalgam8", type=Path, required=True,
                        help="absolute or relative path to the built native driver")
    parser.add_argument("--repo-root", type=Path, required=True,
                        help="trusted libstone checkout containing Millstone and the target descriptors")
    parser.add_argument("--kernel", choices=[PILOT], default=PILOT)
    parser.add_argument("--output", required=True,
                         help="helper path; its parent directory must already exist")
    parser.add_argument("--cc", default=os.environ.get("CC", "cc"),
                        help="single trusted Linux C compiler executable, with static libc available")
    try:
        print(precompile(parser.parse_args()))
    except (OSError, ValueError, RuntimeError) as error:
        print(f"tilly kernel AOT: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
