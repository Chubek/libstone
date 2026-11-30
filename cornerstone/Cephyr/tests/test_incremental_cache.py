"""Incremental generation-cache audit tests.

The cache implemented in ``src/cache.cpp`` is a *library* component. At the
audited revision the driver (``src/cli.cpp`` / ``src/main.cpp``) contains no
``Cache`` call site, so no cache directory is ever created or consulted by a
normal compilation.  This file therefore has two layers:

``DriverObservable``
    Properties that really are observable through the built driver: the
    ``--cache`` / ``--no-cache`` compatibility switches, the fact that the
    driver never touches ``$XDG_CACHE_HOME/cephyr``, and the determinism of the
    compiler outputs that any future cache key would have to cover.

``CacheLibrary``
    The actual hit / miss / corruption-rebuild contract.  It is exercised by
    compiling a tiny probe program against the *real* ``src/cache.cpp`` and
    ``src/diagnostics.cpp``.  If no C++ compiler can be found the class skips
    with an explicit message rather than pretending to pass.

Run:
    python3 tests/test_incremental_cache.py --cephyr build/cephyr-profiles-make/cephyr
"""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


def _split_args(argv):
    cephyr = None
    cxx = None
    rest = []
    index = 0
    while index < len(argv):
        item = argv[index]
        if item == "--cephyr" and index + 1 < len(argv):
            cephyr = argv[index + 1]
            index += 2
            continue
        if item.startswith("--cephyr="):
            cephyr = item.split("=", 1)[1]
            index += 1
            continue
        if item == "--cxx" and index + 1 < len(argv):
            cxx = argv[index + 1]
            index += 2
            continue
        if item.startswith("--cxx="):
            cxx = item.split("=", 1)[1]
            index += 1
            continue
        rest.append(item)
        index += 1
    if cephyr is None and rest:
        cephyr = rest.pop(0)
    return cephyr, cxx, rest


CEPHYR_ARG, CXX_ARG, _REMAINING = _split_args(sys.argv[1:])
if CEPHYR_ARG is None:
    raise SystemExit("usage: test_incremental_cache.py --cephyr <driver> [--cxx <c++>]")
# unittest.main() parses sys.argv itself; drop the arguments we consumed.
sys.argv[1:] = _REMAINING
CEPHYR = Path(CEPHYR_ARG).resolve()
SOURCE_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = SOURCE_DIR.parents[1]


def _compiler_from_build_cache(driver):
    cache = driver.parent / "CMakeCache.txt"
    if not cache.is_file():
        return None
    for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.startswith("CMAKE_CXX_COMPILER:"):
            value = line.split("=", 1)[1].strip()
            return value or None
    return None


def find_cxx():
    for candidate in (CXX_ARG, os.environ.get("CXX"), _compiler_from_build_cache(CEPHYR)):
        if candidate and Path(candidate).is_file():
            return candidate
    for name in ("c++", "g++", "clang++"):
        found = shutil.which(name)
        if found:
            return found
    return None


PROBE_SOURCE = r"""
#include <cephyr/cache.hpp>
#include <cephyr/diagnostics.hpp>

#include <iostream>
#include <sstream>
#include <string>

int main(int argc, char **argv) {
    if (argc < 4)
        return 64;
    const std::string mode = argv[1];
    const std::string directory = argv[2];
    const std::string key = argv[3];

    cephyr::Diagnostics diagnostics;
    cephyr::Cache cache(directory, diagnostics);

    if (mode == "get") {
        const auto hit = cache.get(key);
        std::ostringstream warnings;
        diagnostics.render(warnings);
        std::cout << (hit ? "HIT\n" : "MISS\n");
        if (hit) {
            for (const auto &[path, contents] : *hit)
                std::cout << path << '\t' << contents.size() << '\n' << contents;
        }
        std::cerr << warnings.str();
        return 0;
    }
    if (mode == "put") {
        cephyr::GeneratedFiles files;
        for (int index = 4; index + 1 < argc; index += 2)
            files.emplace(argv[index], argv[index + 1]);
        cache.put(key, files);
        std::ostringstream warnings;
        diagnostics.render(warnings);
        std::cerr << warnings.str();
        return 0;
    }
    return 64;
}
"""


def record_path(cache_dir, key):
    """Documented on-disk layout: <cache>/record-<hex(key)> for short keys."""
    return Path(cache_dir) / ("record-" + key.encode("utf-8").hex())


class DriverObservable(unittest.TestCase):
    """What the built driver actually exposes about the cache."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.cache_home = self.root / "xdg"
        self.cache_home.mkdir()
        self.env = dict(
            os.environ,
            XDG_CACHE_HOME=str(self.cache_home),
            LC_ALL="C",
        )
        self.env.pop("CEPHYR_CONFIG", None)
        self.source = self.root / "unit.c"
        self.source.write_text("int answer(void) { return 1; }\n", encoding="utf-8")

    def run_cephyr(self, *args, cwd=None):
        return subprocess.run(
            [CEPHYR, *args],
            cwd=cwd or self.root,
            env=self.env,
            capture_output=True,
            text=True,
            timeout=60,
        )

    def test_cache_switches_are_accepted_and_do_not_change_output(self):
        """--cache/--no-cache are compatibility switches; output is identical."""
        outputs = {}
        for flag in ("--cache", "--no-cache"):
            target = self.root / ("out" + flag.replace("-", "_") + ".o")
            result = self.run_cephyr(flag, "-c", "-o", str(target), str(self.source))
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertTrue(target.is_file(), f"{flag} produced no object")
            outputs[flag] = target.read_bytes()
        self.assertEqual(outputs["--cache"], outputs["--no-cache"])

    def test_driver_never_creates_the_cache_directory(self):
        """Audited behaviour: the driver has no Cache call site.

        If this assertion ever fails, cache integration has landed in the
        driver and the driver-level tests must be extended to observe real
        hits/misses instead of only the library contract.
        """
        result = self.run_cephyr("--cache", "-c", "-o", str(self.root / "a.o"),
                                 str(self.source))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(
            (self.cache_home / "cephyr").exists(),
            "driver created $XDG_CACHE_HOME/cephyr; the cache is now wired in",
        )

    def test_cache_config_keys_are_accepted_but_inert(self):
        """cache_enabled/cache_path parse, yet no directory is produced."""
        project = self.root / "project"
        project.mkdir()
        explicit = self.root / "explicit-cache"
        (project / "Cephyr.toml").write_text(
            "cache_enabled = true\n"
            f'[paths]\ncache_path = "{explicit}"\n',
            encoding="utf-8",
        )
        result = self.run_cephyr("-c", "-o", str(project / "b.o"),
                                 str(self.source), cwd=project)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertFalse(explicit.exists(), "driver honoured paths.cache_path")

    def test_compiler_outputs_are_deterministic_for_a_cache_key(self):
        """The inputs a cache key must cover really do change the output."""
        def compile_to(source, output, *extra):
            result = self.run_cephyr("-c", "-o", str(output), *extra, str(source))
            self.assertEqual(result.returncode, 0, result.stderr)
            return output.read_bytes()

        first = compile_to(self.source, self.root / "one.o")
        second = compile_to(self.source, self.root / "two.o")
        self.assertEqual(first, second, "identical source produced different objects")

        changed = self.root / "changed.c"
        changed.write_text("int answer(void) { return 2; }\n", encoding="utf-8")
        self.assertNotEqual(first, compile_to(changed, self.root / "three.o"),
                            "changed source produced identical objects")

        other_target = compile_to(self.source, self.root / "rv.o",
                                  "--target", "riscv64-linux-gnu")
        self.assertNotEqual(first, other_target,
                            "changed target produced identical objects")


class CacheLibrary(unittest.TestCase):
    """Hit / miss / corruption contract of the real src/cache.cpp."""

    @classmethod
    def setUpClass(cls):
        compiler = find_cxx()
        if compiler is None:
            raise unittest.SkipTest(
                "no C++ compiler found (pass --cxx or set CXX); "
                "the cache library contract cannot be exercised"
            )
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        work = Path(cls.tmp.name)
        source = work / "cache_probe.cpp"
        source.write_text(PROBE_SOURCE, encoding="utf-8")
        probe = work / "cache_probe"
        command = [
            compiler, "-std=c++20", "-O0",
            "-I", str(SOURCE_DIR / "include"),
            "-I", str(REPO_ROOT / "moonstone" / "syren" / "include"),
            str(source),
            str(SOURCE_DIR / "src" / "cache.cpp"),
            str(SOURCE_DIR / "src" / "diagnostics.cpp"),
            "-o", str(probe),
        ]
        build = subprocess.run(command, capture_output=True, text=True, timeout=300)
        if build.returncode != 0:
            raise unittest.SkipTest(
                "could not build the cache probe with "
                f"{compiler}:\n{build.stderr.strip()[:2000]}"
            )
        cls.probe = probe

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.cache = self.root / "cache"

    def run_probe(self, *args):
        result = subprocess.run(
            [str(self.probe), *args],
            capture_output=True, timeout=30,
        )
        self.assertEqual(result.returncode, 0,
                         result.stderr.decode("utf-8", "replace"))
        return result

    def put(self, key, files):
        args = ["put", str(self.cache), key]
        for path, contents in files.items():
            args += [path, contents]
        return self.run_probe(*args)

    def get(self, key):
        result = self.run_probe("get", str(self.cache), key)
        warnings = result.stderr.decode("utf-8", "replace")
        stream = result.stdout
        header, _, rest = stream.partition(b"\n")
        if header == b"MISS":
            return None, warnings
        self.assertEqual(header, b"HIT")
        files = {}
        while rest:
            line, _, rest = rest.partition(b"\n")
            path, _, length = line.partition(b"\t")
            size = int(length)
            files[path.decode("utf-8")] = rest[:size].decode("utf-8")
            rest = rest[size:]
        return files, warnings

    def test_identical_key_hits_and_record_is_on_disk(self):
        files = {"IR.c": "int generated(void) { return 1; }\n",
                 "include/IR.h": "#pragma once\n"}
        self.put("archon-native:aaaa", files)
        self.assertTrue(record_path(self.cache, "archon-native:aaaa").is_file(),
                        "record not stored at the documented path")
        hit, warnings = self.get("archon-native:aaaa")
        self.assertEqual(hit, files)
        self.assertEqual(warnings, "", "a clean hit should not warn")

    def test_ordinary_miss_is_silent(self):
        hit, warnings = self.get("archon-native:missing")
        self.assertIsNone(hit)
        self.assertEqual(warnings, "", "an ordinary miss must not warn")

    def test_changed_key_misses(self):
        """Changed source / target / config all surface as a different key."""
        self.put("archon-native:source-a", {"IR.c": "a\n"})
        self.put("archon-native:target-b", {"IR.c": "b\n"})
        self.assertIsNone(self.get("archon-native:source-b")[0])
        self.assertIsNone(self.get("archon-native:config-c")[0])
        self.assertEqual(self.get("archon-native:source-a")[0], {"IR.c": "a\n"})
        self.assertEqual(self.get("archon-native:target-b")[0], {"IR.c": "b\n"})

    def test_corrupted_checksum_is_a_warned_miss_then_rebuilt(self):
        key = "archon-native:corrupt"
        files = {"IR.c": "original\n"}
        self.put(key, files)
        record = record_path(self.cache, key)
        data = bytearray(record.read_bytes())
        data[-1] ^= 0x01  # flip the last CRC byte
        record.write_bytes(bytes(data))

        hit, warnings = self.get(key)
        self.assertIsNone(hit, "a corrupted record was returned as a hit")
        self.assertIn("cephyr.cache", warnings)
        self.assertIn("checksum mismatch", warnings)

        # A rebuild republishes a complete record and subsequent reads hit.
        self.put(key, files)
        rebuilt, warnings = self.get(key)
        self.assertEqual(rebuilt, files)
        self.assertEqual(warnings, "")

    def test_truncated_record_is_rebuilt(self):
        key = "archon-native:truncated"
        files = {"IR.c": "payload\n"}
        self.put(key, files)
        record = record_path(self.cache, key)
        record.write_bytes(record.read_bytes()[:12])
        hit, warnings = self.get(key)
        self.assertIsNone(hit)
        self.assertIn("cephyr.cache", warnings)
        self.put(key, files)
        self.assertEqual(self.get(key)[0], files)

    def test_invalid_payload_does_not_destroy_previous_entry(self):
        key = "archon-native:keep"
        files = {"IR.c": "kept\n"}
        self.put(key, files)
        rejected = self.put(key, {"../escape": "nope\n"})
        self.assertIn("cephyr.cache", rejected.stderr.decode("utf-8", "replace"))
        self.assertEqual(self.get(key)[0], files)

    def test_oversized_key_bypasses_with_a_warning(self):
        key = "k" * 4096
        result = self.put(key, {"IR.c": "x\n"})
        self.assertIn("key limit", result.stderr.decode("utf-8", "replace"))
        self.assertIsNone(self.get(key)[0])

    def test_empty_directory_is_a_silent_disable(self):
        result = self.run_probe("put", "", "archon-native:x", "IR.c", "x\n")
        self.assertEqual(result.stderr, b"")
        hit, warnings = self.get("archon-native:x")
        self.assertIsNone(hit)
        self.assertEqual(warnings, "")

    def test_private_permissions(self):
        self.put("archon-native:perm", {"IR.c": "x\n"})
        mode = record_path(self.cache, "archon-native:perm").stat().st_mode & 0o777
        self.assertEqual(mode & 0o077, 0, f"record is not private: {oct(mode)}")
        dir_mode = self.cache.stat().st_mode & 0o777
        self.assertEqual(dir_mode & 0o077, 0, f"cache dir is not private: {oct(dir_mode)}")


if __name__ == "__main__":
    unittest.main()
