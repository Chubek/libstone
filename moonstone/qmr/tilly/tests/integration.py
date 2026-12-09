"""End-to-end tests for the Tilly CLI and real Mune runner."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

PKG = Path(__file__).resolve().parents[1]
CLI = PKG / "qmr"
EXAMPLES = PKG.parent / "examples"
NATIVE = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None


def cli(*args):
    return subprocess.run([sys.executable, CLI, *args], check=False,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)


def ok(expected, *args):
    p = cli(*args)
    assert p.returncode == 0, (args, p.stderr)
    assert p.stdout == expected, (args, p.stdout, expected)
    assert not p.stderr, (args, p.stderr)
    if NATIVE:
        n = subprocess.run([NATIVE, *args], check=True,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15)
        assert n.stdout == p.stdout, (args, n.stdout, p.stdout)


def fails(needle, *args):
    p = cli(*args)
    assert p.returncode != 0 and not p.stdout and needle in p.stderr, (args, p)
    return p.stderr


ok(b"Hello, Zo\xc3\xab &amp; Ada!\n", EXAMPLES / "greeting.qmr", "--define", "name=Zoë & Ada")
ok(b'Hello, "Grace Hopper"!\n', EXAMPLES / "greeting.qmr",
   "--codec", "json", "--data", EXAMPLES / "data.json")
ok(b"OK\n", EXAMPLES / "layout.qmr", "--data", EXAMPLES / "data.json", "--check")
assert b"<li>Ada Lovelace</li>" in cli(EXAMPLES / "layout.qmr",
                                    "--data", EXAMPLES / "data.json").stdout

with tempfile.TemporaryDirectory(prefix="qmr-tilly-test-") as tmp:
    root = Path(tmp)
    main = root / "main.qmr"
    # Separate temporary roots or remove intentionally malformed templates so
    # another test does not compile them as potential includes.
    main.write_text('A {# hidden #} {{- "}}" -}} B {{{ data.value }}} {{ data.value }}')
    ok(b"A }}B <x> &lt;x&gt;", main, "--define", "value=<x>")
    main.write_text("{% if data.enabled then %}{{ data.nested.v }}{% else %}off{% end %}")
    data = root / "data.json"
    data.write_text(json.dumps({"enabled": True, "nested": {"v": "雪 &"}}))
    ok("雪 &amp;".encode(), main, "--data", data)
    data.write_text('{"enabled":true,"enabled":false}')
    fails(b"duplicate key", main, "--data", data)

    main.write_text("{% local x = 'Ada' %}{% include 'inner.qmr', {item=x} %}")
    inner = root / "inner.qmr"
    inner.write_text("{{ vars.item }}")
    ok(b"Ada", main)
    inner.write_text("{% include 'main.qmr' %}")
    fails(b"QMR_INCLUDE_CYCLE", main)
    inner.write_text("first\n{{ data. }}")
    fails(b"inner.qmr:2:", main)
    inner.unlink()
    main.write_text("{% include '../outside.qmr' %}")
    fails(b"traversal", main)
    main.write_text("{% include 'alias.qmr' %}")
    (root / "alias.qmr").symlink_to(EXAMPLES / "greeting.qmr")
    fails(b"unknown template", main)
    main.write_text("line\n{{ 'unclosed")
    fails(b"main.qmr:2:1:", main)
    main.write_text("{{ 'abcd' }}")
    fails(b"QMR_OUTPUT", main, "--max-output", "3")
    main.write_text("{% while true do end %}")
    p = cli(main)
    assert p.returncode and not p.stdout and p.stderr, p
    main.write_text("{{ type(io) }} {{ type(os) }} {{ type(require) }}")
    p = cli(main)
    assert p.returncode == 0 and p.stdout == b"nil nil nil", p

print("QMR Tilly/Mune integration passed" + (" with native output comparisons" if NATIVE else ""))
