import argparse
import json
import os
from pathlib import Path
import subprocess


CASES = {
    "json": (b'{"text":"\\u03bb","values":[true,null,0]}', b'{"a":1} {"b":2}'),
    "bson": (
        b"\x0c\x00\x00\x00\x10n\x00\x2a\x00\x00\x00\x00",
        b"\x05\x00\x00\x00\x01",  # No document terminator.
    ),
    "cbor": (b"\xa1\x61n\x18\x2a", b"\x62\x61"),  # Truncated text string.
    "protobuf": (b"\x08\x96\x01\x12\x02ab", b"\x12\x04ab"),
    "yaml": (b"---\ntext: \xce\xbb\nvalues: [true, null, 0]\n", b"a: [one, two\n"),
    "toml": (b'[settings]\nname = "hello"\nvalues = [1, 2]\n', b"[settings]\na = [1,\n"),
    "ini": (b"[settings]\nname=hello\nvalue=two\n", b"[settings\nname=hello\n"),
    "sexp": (b'(settings (name "hello") (values 1 2))\n', b'(settings "hello"'),
    "capnproto": (
        b"\x00\x00\x00\x00\x01\x00\x00\x00" + b"\x00" * 8,
        b"\x00\x00\x00\x00\x01\x00\x00\x00",  # Root segment is missing.
    ),
}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("cli", type=Path)
    parser.add_argument("formats", nargs="+")
    args = parser.parse_args()

    env = os.environ.copy()
    for key in ("SKML_STD_PATH", "SKEMATA_SPECS_PATH", "SKEMATA_EXTN1_PATH", "SKEMATA_PLUGINS_PATH"):
        env.pop(key, None)

    def cli(action, name, data=b"", success=True):
        result = subprocess.run([args.cli, action, name], input=data, capture_output=True, env=env)
        expected = 0 if success else 1
        if result.returncode != expected:
            raise AssertionError(f"{action} {name}: exit {result.returncode}: {result.stderr!r}")
        return result.stdout

    for name in args.formats:
        if name not in CASES:
            continue
        valid, invalid = CASES[name]
        cli("check", name)
        assert json.loads(cli("ir", name))["name"] == name
        assert cli("validate", name, valid) == b""
        for action in ("serialize", "deserialize", "validate"):
            assert cli(action, name, invalid, success=False) == b""
        wire = cli("serialize", name, valid)
        cli("validate", name, wire)
        assert cli("deserialize", name, wire) == valid


if __name__ == "__main__":
    main()
