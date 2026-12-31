import os
from pathlib import Path
import struct
import subprocess
import sys


def bson_document(elements=b""):
    return struct.pack("<i", len(elements) + 5) + elements + b"\0"


def main():
    cli = Path(sys.argv[1]).resolve()
    options = sys.argv[2:]
    environment = os.environ.copy()
    for key in ("SKML_STD_PATH", "SKEMATA_SPECS_PATH", "SKEMATA_EXTN1_PATH", "SKEMATA_PLUGINS_PATH"):
        environment.pop(key, None)

    def run(operation, name, data=b"", success=True):
        command = [cli, *options, operation, name]
        result = subprocess.run(command, input=data, capture_output=True, env=environment)
        expected = 0 if success else 1
        assert result.returncode == expected, (command, data.hex(), result.returncode, result.stderr)
        if not success:
            assert result.stdout == b"" and result.stderr, (command, result)
        return result.stdout

    def round_trips(name, examples):
        for wire in examples:
            assert run("validate", name, wire) == b""
            serialized = run("serialize", name, wire)
            assert serialized == wire
            assert run("deserialize", name, serialized) == wire
        run("generate", name, success=False)

    empty_bson = bson_document()
    array = bson_document(b"\x10" b"0\0" b"\x2a\0\0\0" b"\x08" b"1\0" b"\x01")
    legacy_binary = b"\x05" b"bin\0" b"\x07\0\0\0\x02\x03\0\0\0abc"
    text = b"\x02" b"text\0" b"\x05\0\0\0a\0\xc3\xa9\0"
    scope = b"\x0f" b"code\0" b"\x0f\0\0\0\x02\0\0\0x\0" + empty_bson
    bson = bson_document(b"\x04" b"values\0" + array + legacy_binary + text + scope)
    nested_bson = empty_bson
    for _ in range(64):
        nested_bson = bson_document(b"\x03" b"child\0" + nested_bson)
    round_trips("bson", [empty_bson, bson, nested_bson])

    for bad in (
        b"",
        bson[:-1],
        empty_bson + empty_bson,
        bson_document(b"\x08" b"a\0" b"\x02"),
        bson_document(b"\x00" b"a\0"),
        bson_document(b"\x04" b"a\0" + bson_document(b"\x0a01\0")),
        bson_document(legacy_binary.replace(b"\x03\0\0\0abc", b"\x02\0\0\0abc")),
        bson_document(text.replace(b"\xc3\xa9", b"\xc0\xa9")),
        bson_document(scope[:-1]),
        bson_document(b"\x03" b"child\0" + nested_bson),
    ):
        run("validate", "bson", bad, success=False)
    run("serialize", "bson", b"", success=False)
    run("deserialize", "bson", bson[:-1], success=False)

    # Indefinite map, UTF-8 chunks, tagged binary string, half float, simple value.
    cbor = bytes.fromhex("bf 61 78 7f 62 c3 a9 61 61 ff 61 79 83 d8 25 43 00 ff 03"
                         " f9 7e 00 f8 20 ff")
    round_trips("cbor", [b"\xf6", b"\x18\x00", cbor, b"\x81" * 64 + b"\xf6"])
    for malformed in (
        "",
        "00 00",
        "ff",
        "bf 01 ff",
        "7f 41 61 ff",  # chunk is a byte string
        "7f 61 c3 61 a9 ff",  # UTF-8 must not straddle chunks
        "9f 01",
        "d8 25",
        "f8 14",
        "5b ff ff ff ff ff ff ff ff",
        "bb ff ff ff ff ff ff ff ff",
    ):
        run("validate", "cbor", bytes.fromhex(malformed), success=False)
    run("validate", "cbor", b"\x81" * 65 + b"\xf6", success=False)
    run("serialize", "cbor", b"", success=False)
    run("deserialize", "cbor", cbor[:-1], success=False)

    # Nonminimal varint, opaque bytes, group, fixed64, fixed32, maximum field number.
    protobuf = bytes.fromhex("08 81 00 12 02 ff 00 1b 08 00 1c"
                             " 21 01 02 03 04 05 06 07 08 2d 01 02 03 04"
                             " f8 ff ff ff 0f 01")
    round_trips("protobuf", [b"", protobuf, b"\x0b" * 64 + b"\x0c" * 64])
    for malformed in (
        "00",
        "08",
        "08 ff ff ff ff ff ff ff ff ff 02",
        "0a 02 01",
        "0b",
        "0b 14",
        "0c",
        "0e",
        "0f",
        "80 80 80 80 10 01",
    ):
        run("validate", "protobuf", bytes.fromhex(malformed), success=False)
    run("validate", "protobuf", b"\x0b" * 65 + b"\x0c" * 65, success=False)
    run("serialize", "protobuf", b"\x00", success=False)
    run("deserialize", "protobuf", protobuf[:-1], success=False)


if __name__ == "__main__":
    main()
