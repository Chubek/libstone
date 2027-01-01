#!/usr/bin/env python3
"""Build and boot a diskless x86-64 Linux guest for the demo kernel provider."""

import argparse
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile


def initramfs(archive, entries):
    """Write Linux's newc archive, including a serial console device node."""
    for ino, (name, mode, data, major, minor) in enumerate(
        [*entries, ("TRAILER!!!", 0, b"", 0, 0)], 1
    ):
        name = name.encode("ascii") + b"\0"
        fields = (ino, mode, 0, 0, 1, 0, len(data), 0, 0, major, minor, len(name), 0)
        archive.write(b"070701" + "".join(f"{word:08x}" for word in fields).encode("ascii"))
        for part in (name, data):
            archive.write(part)
            archive.write(b"\0" * (-archive.tell() % 4))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel", required=True, type=Path, help="guest x86-64 bzImage")
    parser.add_argument("--headers", required=True, type=Path, help="matching configured Kbuild tree")
    args = parser.parse_args()
    project = Path(__file__).resolve().parents[1]
    root = project.parents[1]
    with tempfile.TemporaryDirectory(prefix="archcompute-kdev-") as work:
        work = Path(work)
        driver = work / "drivers" / "linux"
        shutil.copytree(project / "drivers" / "linux", driver, ignore=shutil.ignore_patterns(
            "*.o", "*.ko", "*.mod*", ".*", "Module.symvers", "modules.order"
        ))
        (work / "include").symlink_to(project / "include", target_is_directory=True)
        subprocess.run(["make", "-C", str(args.headers.resolve()), f"M={driver}", "modules"],
                       check=True, timeout=120)
        guest = work / "init"
        subprocess.run([
            os.getenv("CXX", "c++"), "-std=c++20", "-O2", "-static", "-pthread",
            "-I", str(project / "include"), "-isystem", str(root / "leadstone" / "Grafitt" / "include"),
            "-isystem", str(root / "leadstone" / "Simdette" / "include"),
            str(project / "tests" / "linux_kdev_guest.cpp"),
            *(str(project / "src" / source) for source in ("model.cpp", "cpu.cpp", "kdev.cpp")),
            "-o", str(guest),
        ], check=True, timeout=120)
        ram = work / "root.cpio"
        with ram.open("wb") as archive:
            initramfs(archive, [
                ("dev", stat.S_IFDIR | 0o755, b"", 0, 0),
                ("dev/console", stat.S_IFCHR | 0o600, b"", 5, 1),
                ("init", stat.S_IFREG | 0o755, guest.read_bytes(), 0, 0),
                ("acdemo.ko", stat.S_IFREG | 0o644, (driver / "acdemo.ko").read_bytes(), 0, 0),
            ])
        result = subprocess.run([
            "qemu-system-x86_64", "-accel", "tcg", "-m", "768", "-nodefaults",
            "-display", "none", "-serial", "stdio", "-monitor", "none", "-nic", "none", "-no-reboot",
            "-kernel", str(args.kernel.resolve()), "-initrd", str(ram),
            "-append", "console=ttyS0 rdinit=/init loglevel=4 panic=-1",
        ], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=120)
        print(result.stdout, end="")
        if result.returncode or not any(
            line.startswith("ARCHCOMPUTE_KDEV_PASS:") for line in result.stdout.splitlines()
        ):
            raise SystemExit("ArchCompute kernel guest did not pass")


if __name__ == "__main__":
    main()
