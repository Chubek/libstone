import pathlib
import subprocess
import sys

cli = sys.argv[1]
example = pathlib.Path("examples/sum.seq").read_bytes()


def run(*args, data=b""):
    return subprocess.run([cli, *args], input=data, capture_output=True)


assert run("--help").returncode == 0
assert run("--help", "unexpected").returncode != 0
assert run("help", "unexpected").returncode != 0
assert run("--version", "unexpected").returncode != 0
assert run("verify", "-", data=example).stdout == b"verified\n"
assert run("verify", "-", data=example + b"\0").returncode != 0
assert run("verify", "-", data=b"x" * (8 * 1024 * 1024 + 1)).returncode != 0
for payload in (b"", b"hello", b"hello\n", b"hello\n\n"):
    result = run("library", "std.sink.write", data=payload)
    assert result.returncode == 0, result.stderr
    assert result.stdout == payload + b"\n"
    assert result.stderr == payload
assert run("library", "missing", data=b"").returncode != 0
if pathlib.Path("/dev/full").exists():
    with open("/dev/full", "wb") as full:
        result = subprocess.run(
            [cli, "library", "std.version.get"], input=b"",
            stdout=full, stderr=subprocess.PIPE,
        )
        assert result.returncode != 0
