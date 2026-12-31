import os
from pathlib import Path
import struct
import subprocess
import sys


def capnproto_frame(*segments, padding=0):
    sizes = [len(segment) // 8 for segment in segments]
    assert all(len(segment) % 8 == 0 for segment in segments)
    if len(segments) % 2 == 0:
        sizes.append(padding)
    return struct.pack(f"<{1 + len(sizes)}I", len(segments) - 1, *sizes) + b"".join(segments)


def main():
    cli, *options = sys.argv[1:]
    environment = os.environ.copy()
    for key in ("SKML_STD_PATH", "SKEMATA_SPECS_PATH", "SKEMATA_EXTN1_PATH", "SKEMATA_PLUGINS_PATH"):
        environment.pop(key, None)

    def run(action, name, data):
        return subprocess.run(
            [Path(cli).resolve(), *options, action, name],
            input=data,
            capture_output=True,
            env=environment,
        )

    def accept(name, *documents):
        for data in documents:
            for action, expected in (("validate", b""), ("serialize", data), ("deserialize", data)):
                result = run(action, name, data)
                assert result.returncode == 0, (name, action, result.stderr)
                assert result.stdout == expected, (name, action, result.stdout)

    def reject(name, *documents):
        diagnostic = {"ini": b"ini", "sexp": b"s-expression", "capnproto": b"cap'n proto"}[name]
        for data in documents:
            for action in ("validate", "serialize", "deserialize"):
                result = run(action, name, data)
                assert result.returncode == 1, (name, action, data[:40], result.returncode)
                assert not result.stdout
                assert diagnostic in result.stderr.lower(), (name, action, result.stderr)

    accept(
        "ini",
        b"",
        b"\xef\xbb\xbf",
        '\ufeff  ; note\r\nx = "a;b#c=d" \n[日本語]\r\nz=\r\nz=two\n[日本語]\nz=three'.encode(),
    )
    reject(
        "ini",
        b"[\t ]\n",
        b"[[nested]]\n",
        b"[settings] ; tail\n",
        b"  =empty key\n",
        b"option: value\n",
        b"x=y\r",
        b"x=y\0z",
        b"# invalid \xff",
    )

    accept(
        "sexp",
        b"()",
        b"; header\r\n'(a . (b \"a\\\"b\\n\\r\\t\\\\\")) ; trailing comment",
        "(... 字 1 #t)".encode(),
        b"(" * 256 + b")" * 256,
        b"'" * 256 + b"leaf",
    )
    reject(
        "sexp",
        b"",
        b"; comment",
        b")(",
        b"'",
        b'(a "open)',
        b'"invalid\\q"',
        b'"raw\nline"',
        b"(. a)",
        b"(a .)",
        b"(a . b c)",
        b"a b",
        b"a\0",
        b"(a) ;\x7f",
        b"(" * 257 + b")" * 257,
        b"'" + b"(" * 256 + b")" * 256,
    )

    root = bytes(8)
    frame = capnproto_frame(root)
    accept(
        "capnproto",
        frame,
        capnproto_frame(root, b"", padding=0xFF),
        capnproto_frame(root, b"seg-one!", b"seg-two!"),
        capnproto_frame(root, *([b""] * 511)),
        capnproto_frame(b"\xff" * 8),  # Framing leaves even an invalid root pointer opaque.
    )
    reject(
        "capnproto",
        b"",
        bytes(8),
        b"\x10\x01\x00\x00",  # A packed frame.
        frame[:-1],
        frame + b"\0",
        frame + frame,
        struct.pack("<3I", 1, 1, 0),  # Even segment count requires a padding entry.
        struct.pack("<2I", 0xFFFFFFFF, 1) + root,
        struct.pack("<2I", 0, 0xFFFFFFFF) + root,
        capnproto_frame(root, *([b""] * 512)),
    )


if __name__ == "__main__":
    main()
