"""Compile source for targets with external, format-specific toolchains."""

import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from .diagnostics import ArchMLError


TARGETS = ("nvptx", "directx", "sycl")


def _run(target, compiler, *args):
    try:
        result = subprocess.run(
            [os.fspath(compiler), *map(os.fspath, args)],
            stdin=subprocess.DEVNULL, capture_output=True, check=False,
        )
    except OSError as exc:
        raise ArchMLError(f"{target}: cannot run {os.fspath(compiler)!r}: {exc}") from exc
    if result.returncode:
        diagnostics = (result.stderr or result.stdout).decode("utf-8", errors="replace").strip()
        message = f"{target}: {os.fspath(compiler)!r} exited with status {result.returncode}"
        raise ArchMLError(f"{message}: {diagnostics}" if diagnostics else message)


def compile_target(target, source, *, compiler=None, llc=None, spirv_val=None) -> bytes:
    """Return a PTX, DXIL container, or validated OpenCL SPIR-V device module."""
    if target not in TARGETS:
        raise ArchMLError(f"unknown source compiler target {target!r}")
    if target != "sycl" and (llc is not None or spirv_val is not None):
        raise ArchMLError("LLVM and SPIR-V validator overrides are only for SYCL; use compiler otherwise")
    source = Path(source).absolute()
    if not source.is_file():
        raise ArchMLError(f"{target}: source file not found: {source}")

    with TemporaryDirectory(prefix="archml-target-") as directory:
        work = Path(directory)
        if target == "nvptx":
            output = work / "output.ptx"
            _run(target, compiler or "llc", "-mtriple=nvptx64-nvidia-cuda", "-mcpu=sm_75",
                 "-mattr=+ptx63", "-O0", "-filetype=asm", "-o", output, source)
        elif target == "directx":
            output = work / "output.dxil"
            _run(target, compiler or "dxc", "-T", "cs_6_0", "-E", "main", "-Fo", output, source)
        else:
            bitcode = work / "device.bc"
            output = work / "output.spv"
            _run(target, compiler or "clang++", "-fsycl", "-fsycl-device-only", "--no-offloadlib",
                 "-O2", "-emit-llvm", "-c", source, "-o", bitcode)
            _run(target, llc or "llc", "-mtriple=spirv64v1.2-unknown-unknown",
                 "-filetype=obj", "-o", output, bitcode)
            _run(target, spirv_val or "spirv-val", "--target-env", "opencl2.2", output)
        if not output.is_file() or output.stat().st_size == 0:
            raise ArchMLError(f"{target}: toolchain produced no output")
        return output.read_bytes()
