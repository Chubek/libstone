#!/usr/bin/env python3
"""Regression test for `cmake --install` packaging of Cephyr's native tools.

The install rules used to install the package-private tools with
`install(TARGETS cephyr_sandas cephyr_qobjld ...)`.  When CMake cannot rewrite
the install RPATH in place it emits a relink rule whose output lives in
`CMakeFiles/CMakeRelink.dir` and is produced only by the `install` build target
(`make install` / `ninja install`).  `cmake --install` never runs that relink,
so it failed with:

    file INSTALL cannot find ".../CMakeFiles/CMakeRelink.dir/sandstone-as"

This test performs a real `cmake --install` into a scratch prefix and checks
that the packaged tools and native packages are present, executable and not
taken from a relink directory.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


BUILD_DIR = None
PREFIX = None
CMAKE = "cmake"
CONFIG = ""

TOOLS = ("sandstone-as", "qobjld")
BANKS = ("amd64", "aarch64", "rv64im")
NATIVE_ARCHES = ("AMD64", "AArch64", "RISCV64IM")
NATIVE_FILES = ("provider.archdb", "sources.sha256", "crt0.o", "libc.a")


def is_executable(path):
    return path.is_file() and os.access(path, os.X_OK)


def is_elf(path):
    with path.open("rb") as handle:
        return handle.read(4) == b"\x7fELF"


class InstallPackagingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build_dir = Path(BUILD_DIR).resolve()
        if not (cls.build_dir / "CMakeCache.txt").is_file():
            raise unittest.SkipTest(f"{cls.build_dir} is not a configured build tree")
        cls.owned_prefix = PREFIX is None
        if cls.owned_prefix:
            cls.prefix = Path(tempfile.mkdtemp(prefix="cephyr-install-"))
        else:
            cls.prefix = Path(PREFIX).resolve()
            shutil.rmtree(cls.prefix, ignore_errors=True)
        command = [CMAKE, "--install", str(cls.build_dir), "--prefix", str(cls.prefix)]
        if CONFIG:
            command += ["--config", CONFIG]
        cls.install_command = command
        cls.install = subprocess.run(command, capture_output=True, text=True)
        cls.install_output = cls.install.stdout + cls.install.stderr

    @classmethod
    def tearDownClass(cls):
        if getattr(cls, "owned_prefix", False):
            shutil.rmtree(getattr(cls, "prefix", None), ignore_errors=True)

    def test_install_succeeds(self):
        self.assertEqual(
            self.install.returncode,
            0,
            f"{' '.join(self.install_command)} failed:\n{self.install_output}",
        )

    def test_install_does_not_use_relink_artifacts(self):
        # install(TARGETS) would reference a CMakeRelink.dir copy that
        # `cmake --install` does not build.
        self.assertNotIn("CMakeRelink.dir", self.install_output)

    def test_packaged_tools_are_installed_and_executable(self):
        tools = self.prefix / "share" / "cephyr" / "native-packages" / "tools"
        for name in TOOLS:
            with self.subTest(tool=name):
                path = tools / name
                self.assertTrue(path.is_file(), f"missing packaged tool: {path}")
                self.assertTrue(is_executable(path), f"packaged tool not executable: {path}")
                self.assertTrue(is_elf(path), f"packaged tool is not an ELF binary: {path}")
                self.assertGreater(path.stat().st_size, 0, f"packaged tool is empty: {path}")

    def test_packaged_tools_match_the_build_tree(self):
        # A relinked copy would differ from the built executable; these tools
        # link only static libraries, so the packaged file is the built file.
        tools = self.prefix / "share" / "cephyr" / "native-packages" / "tools"
        built = self.build_dir / "native-packages" / "tools"
        for name in TOOLS:
            with self.subTest(tool=name):
                installed_path = tools / name
                built_path = built / name
                if not built_path.is_file():
                    self.skipTest(f"{built_path} was not built")
                self.assertEqual(
                    installed_path.read_bytes(),
                    built_path.read_bytes(),
                    f"packaged {name} is not the built executable",
                )

    def test_native_packages_are_installed(self):
        packages = self.prefix / "share" / "cephyr" / "native-packages"
        for arch in NATIVE_ARCHES:
            backend = packages / arch / "libbackend.so"
            with self.subTest(arch=arch):
                self.assertTrue(backend.is_file(), f"missing backend module: {backend}")
                self.assertTrue(is_elf(backend), f"backend module is not ELF: {backend}")
                for name in NATIVE_FILES:
                    path = packages / arch / name
                    self.assertTrue(path.is_file(), f"missing native package file: {path}")
                    self.assertGreater(path.stat().st_size, 0, f"empty native package file: {path}")

    def test_bank_specs_are_installed(self):
        banks = self.prefix / "share" / "cephyr" / "native-packages" / "banks"
        for bank in BANKS:
            path = banks / f"{bank}.symas"
            with self.subTest(bank=bank):
                self.assertTrue(path.is_file(), f"missing bank spec: {path}")
                self.assertGreater(path.stat().st_size, 0, f"empty bank spec: {path}")

    def test_driver_is_installed_and_runnable(self):
        driver = self.prefix / "bin" / "cephyr"
        self.assertTrue(is_executable(driver), f"missing installed driver: {driver}")
        result = subprocess.run([str(driver), "--version"], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


def main(argv):
    global BUILD_DIR, PREFIX, CMAKE, CONFIG
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, help="configured and built Cephyr tree")
    parser.add_argument("--prefix", help="scratch install prefix (a temporary directory by default)")
    parser.add_argument("--cmake", default=os.environ.get("CMAKE", "cmake"))
    parser.add_argument("--config", default="", help="install configuration for multi-config generators")
    args, remaining = parser.parse_known_args(argv)
    BUILD_DIR = args.build_dir
    PREFIX = args.prefix
    CMAKE = args.cmake
    CONFIG = args.config
    unittest.main(argv=[sys.argv[0], *remaining])


if __name__ == "__main__":
    main(sys.argv[1:])
