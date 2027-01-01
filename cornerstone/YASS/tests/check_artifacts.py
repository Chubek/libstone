#!/usr/bin/env python3
"""Check artifact publication, makefile names, and replay input integrity."""
import hashlib
import os
from pathlib import Path
import shutil
import socket
import stat
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
YASS = Path(sys.argv[1]).resolve()
PROFILE = ROOT / "profiles/UnaryGen.yass"
UTILITY = ROOT / "examples/complement.util"


def run(*args, ok=True, error=None):
    result = subprocess.run([str(x) for x in args], cwd=ROOT, capture_output=True,
                            text=True, timeout=180)
    assert (result.returncode == 0) == ok, (args, result)
    if error is not None:
        assert error in result.stderr, result.stderr


def check_manifest(bundle):
    paths = {path.name for path in bundle.iterdir()} - {"SHA256SUMS"}
    for line in (bundle / "SHA256SUMS").read_text().splitlines():
        digest, name = line.split("  ", 1)
        paths.remove(name)
        assert digest == hashlib.sha256((bundle / name).read_bytes()).hexdigest()
    assert not paths, paths


def check_publication(tmp):
    # Pause the real compiler to let the test inspect staging and race publish.
    wrappers = tmp / "wrappers"
    wrappers.mkdir()
    compiler = wrappers / "c++"
    compiler.write_text("""#!/usr/bin/env python3
import os
import socket
import sys

with socket.socket(socket.AF_UNIX) as gate:
    gate.connect(os.environ["YASS_TEST_GATE"])
    gate.sendall(os.fsencode(os.getcwd()) + b"\\0")
    if gate.recv(1) != b"1":
        sys.exit(1)
compiler = os.environ["YASS_TEST_CXX"]
os.execv(compiler, [compiler, *sys.argv[1:]])
""")
    compiler.chmod(0o755)
    compiler_path = shutil.which("c++")
    assert compiler_path is not None
    gate_path = tmp / "gate"
    env = dict(os.environ, PATH=f"{wrappers}{os.pathsep}{os.environ['PATH']}",
               YASS_TEST_GATE=str(gate_path), YASS_TEST_CXX=compiler_path)

    with socket.socket(socket.AF_UNIX) as gate:
        gate.bind(str(gate_path))
        gate.listen()
        gate.settimeout(120)
        for scenario in ("compile failure", "destination race", "published"):
            output = tmp / scenario
            with subprocess.Popen([YASS, "generate", PROFILE, str(output) + "/"],
                                  cwd=ROOT, env=env, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, text=True) as job:
                try:
                    stream, _ = gate.accept()
                    with stream, stream.makefile("rb") as reader:
                        stream.settimeout(10)
                        cwd = bytearray()
                        while (char := reader.read(1)) not in (b"", b"\0"):
                            cwd += char
                        staging = Path(os.fsdecode(bytes(cwd)))
                        assert not output.exists()
                        assert staging.is_relative_to(tmp)
                        assert stat.S_IMODE(staging.parent.stat().st_mode) & 0o077 == 0
                        assert (staging / "generator.cpp").is_file()
                        if scenario == "destination race":
                            output.mkdir()
                            original_inode = output.stat().st_ino
                        stream.sendall(b"0" if scenario == "compile failure" else b"1")
                    stdout, stderr = job.communicate(timeout=180)
                finally:
                    if job.poll() is None:
                        job.kill()
                        job.communicate()
                assert (job.returncode == 0) == (scenario == "published"), (stdout, stderr)
                assert not staging.parent.exists()
            if scenario == "destination race":
                assert output.stat().st_ino == original_inode and not list(output.iterdir())
            elif scenario == "compile failure":
                assert not output.exists()
            else:
                check_manifest(output)
                return output / "UnaryGen"


with tempfile.TemporaryDirectory(prefix="yass-artifacts-") as directory:
    tmp = Path(directory).resolve()
    gen = check_publication(tmp)
    output = tmp / "proof"

    yass_root = Path(os.environ.get("YASS_HOME", ROOT)).resolve()
    run("make", "-C", gen.parent, "-B", f"YASS_ROOT={yass_root}")
    standard = tmp / "standard layout"
    (standard / "build").mkdir(parents=True)
    (standard / "include").symlink_to(yass_root / "include")
    (standard / "build/libyass.a").symlink_to(yass_root / "build/libyass.a")
    conventional_output = standard / "build/generated bundle"
    shutil.copytree(gen.parent, conventional_output)
    run("make", "-C", conventional_output, "-B")

    dangling = tmp / "dangling"
    dangling.symlink_to(tmp / "missing")
    run(YASS, "generate", PROFILE, dangling, ok=False)
    assert dangling.is_symlink() and not dangling.exists()

    for name in ("makefile", "GNUmakefile"):
        profile = tmp / "reserved.yass"
        profile.write_text(PROFILE.read_text().replace("UnaryGen", name, 1))
        run(YASS, "generate", profile, output, ok=False, error="reserved executable name")
        spec = tmp / "reserved.util"
        spec.write_text(UTILITY.read_text().replace("complement", name, 1))
        run(gen, "synthesize", spec, output, ok=False, error="reserved executable name")
        assert not output.exists()

    run(gen, "synthesize", UTILITY, output)
    check_manifest(output)
    run(gen, "replay", UTILITY, output)

    # A duplicate example does not change the checked goal but changes the input.
    altered = tmp / "altered.util"
    altered.write_text(UTILITY.read_text().replace("example 0 65535\n",
                                                   "example 0 65535\n" * 2))
    run(gen, "replay", altered, output, ok=False, error="input artifact mismatch")
    (output / "input.util").write_bytes(altered.read_bytes())
    run(gen, "replay", UTILITY, output, ok=False, error="input artifact mismatch")

print("YASS artifact lifecycle and replay input checks passed")
