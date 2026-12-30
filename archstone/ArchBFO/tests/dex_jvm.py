#!/usr/bin/env python3
"""Fixture-based CLI checks; requires only Python and a built ArchBFO."""

import hashlib
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path


def dex_fixture(order, version, call_sites=False):
    def pack(layout, *values):
        return struct.pack(order + layout, *values)

    strings = [b"I", b"LExample;", b"LExampleInterface;", b"Ljava/lang/Object;",
               b"V", b"VL", b"f", b"m"]
    string_ids = 112
    type_ids = string_ids + 4 * len(strings)
    proto_ids = type_ids + 4 * 5
    field_ids = proto_ids + 12
    method_ids = field_ids + 8
    call_site_ids = method_ids + 8
    class_defs = call_site_ids + (4 if call_sites else 0)
    method_handles = class_defs + 32
    data_off = method_handles + (8 if call_sites else 0)

    # One shared type list, used both by the method's prototype and the class.
    data = bytearray(pack("IHxx", 1, 2))
    string_offsets = []
    for text in strings:
        string_offsets.append(data_off + len(data))
        data.extend(bytes([len(text)]) + text + b"\0")
    class_data = data_off + len(data)
    # One static field (public static) and one direct method (public static
    # native, no code item); both have index zero in their respective lists.
    data.extend(b"\x01\x00\x01\x00\x00\x09\x00\x89\x02\x00")
    call_site = data_off + len(data)
    if call_sites:
        # Encoded array: method handle 0, string 7, method type 0.
        data.extend(b"\x03\x16\x00\x17\x07\x15\x00")
    data.extend(bytes(-len(data) % 4))
    map_off = data_off + len(data)
    entries = [
        (0, 1, 0), (1, len(strings), string_ids), (2, 5, type_ids),
        (3, 1, proto_ids), (4, 1, field_ids), (5, 1, method_ids), (6, 1, class_defs),
        (0x1001, 1, data_off), (0x2002, len(strings), string_offsets[0]),
        (0x2000, 1, class_data), (0x1000, 1, map_off),
    ]
    if call_sites:
        entries.extend([(7, 1, call_site_ids), (8, 1, method_handles), (0x2005, 1, call_site)])
        entries.sort(key=lambda entry: entry[2])
    data.extend(pack("I", len(entries)))
    for kind, count, offset in entries:
        data.extend(pack("HHII", kind, 0, count, offset))

    contents = pack(
        "20I", data_off + len(data), 112, 0x12345678, 0, 0, map_off,
        len(strings), string_ids, 5, type_ids, 1, proto_ids, 1, field_ids,
        1, method_ids, 1, class_defs, len(data), data_off,
    )
    contents += pack("8I", *string_offsets) + pack("5I", 0, 1, 2, 3, 4)
    contents += pack("3I", 5, 4, data_off)  # proto_id
    contents += pack("HHI", 1, 0, 6) + pack("HHI", 1, 0, 7)
    if call_sites:
        contents += pack("I", call_site)
    contents += pack("8I", 1, 1, 3, data_off, 0xffffffff, 0, class_data, 0)
    if call_sites:
        contents += pack("4H", 4, 0, 0, 0)  # invoke-static, method 0
    contents += data
    signed_bytes = hashlib.sha1(contents).digest() + contents
    result = b"dex\n" + version + b"\0" + pack("I", zlib.adler32(signed_bytes)) + signed_bytes
    return result, class_defs, map_off, class_data


def jvm_fixture():
    def utf8(text):
        return struct.pack(">BH", 1, len(text)) + text

    # Pool: Example/Object/interface Class entries, field, method, and attribute
    # names, followed by a Long which occupies slots 10 and 11.
    pool = b"".join([
        utf8(b"Example"), b"\x07\x00\x01", utf8(b"java/lang/Object"), b"\x07\x00\x03",
        utf8(b"f"), utf8(b"J"), utf8(b"ConstantValue"), utf8(b"m"), utf8(b"()V"),
        struct.pack(">BQ", 5, 42), utf8(b"Code"), utf8(b"SourceFile"), utf8(b"Example.java"),
        utf8(b"java/lang/Runnable"), b"\x07\x00\x0f",
    ])
    header = struct.pack(">IHHH", 0xcafebabe, 0, 70, 17)
    declaration = struct.pack(">5H", 0x0421, 2, 4, 1, 16)
    field = struct.pack(">6HIH", 1, 0x0019, 5, 6, 1, 7, 2, 10)
    code = struct.pack(">HHI", 0, 0, 1) + b"\xb1" + struct.pack(">HH", 0, 0)
    method = struct.pack(">6HI", 1, 0x0009, 8, 9, 1, 12, len(code)) + code
    class_attributes = struct.pack(">HHIH", 1, 13, 2, 14)
    return header + pool + declaration + field + method + class_attributes, len(header) + len(pool)


def replace(data, offset, replacement):
    return data[:offset] + replacement + data[offset + len(replacement):]


def main(executable):
    executable = str(Path(executable).resolve())
    formats = Path(__file__).resolve().parents[1] / "formats"
    with tempfile.TemporaryDirectory() as directory:
        temporary = Path(directory)
        ir = temporary / "bfoir"
        ir.mkdir()
        sample = temporary / "input"

        def cli(*args, catalog=formats, success=True):
            result = subprocess.run(
                [executable, "--catalog", str(catalog), *map(str, args)],
                check=False, capture_output=True, text=True,
            )
            assert (result.returncode == 0) == success, (args, result.stderr, result.stdout)
            return result.stdout

        assert {"dex", "dexbe", "jvm_class"} <= set(cli("formats").splitlines())
        for profile in ("dex", "dexbe", "jvm_class"):
            cli("compile", formats / f"{profile}.abfo", "-o", ir / f"{profile}.bfoir")

        def inspect(data, profile):
            sample.write_bytes(data)
            text = cli("inspect", sample)
            assert text.startswith(profile + " ")
            assert text == cli("inspect", sample, catalog=ir)
            cli("verify", sample, "--format", profile)
            copy = temporary / "copy"
            cli("convert", sample, "--format", profile, "-o", copy)
            assert copy.read_bytes() == data
            return text

        def reject(data, profile):
            sample.write_bytes(data)
            cli("verify", sample, success=False)
            cli("verify", sample, "--format", profile, success=False)

        for order, profile in (("<", "dex"), (">", "dexbe")):
            for version in (b"035", b"037", b"038", b"039", b"040"):
                dex, classes, map_off, class_data = dex_fixture(order, version)
                text = inspect(dex, profile)
                assert "classes[0] name=LExample;" in text
                assert "class_data[0] class_index=0x1 direct_methods_count=0x1" in text
                assert "interfaces[0] class_index=0x1 index=0x0 type_index=0x2" in text
                assert "parameters[0] index=0x0 proto_index=0x0 type_index=0x2" in text
            reject(replace(dex, 4, b"036"), profile)
            reject(replace(dex, 4, b"041"), profile)
            reject(dex[:-1], profile)
            reject(replace(dex, 36, struct.pack(order + "I", 120)), profile)
            reject(replace(dex, 64, struct.pack(order + "I", 65536)), profile)
            reject(replace(dex, classes + 12, struct.pack(order + "I", len(dex) - 2)), profile)
            reject(replace(dex, class_data, b"\x80\x80\x80\x80\x80\x00"), profile)
            reject(replace(dex, map_off + 4 + 12, struct.pack(order + "H", 0)), profile)
            reject(replace(dex, map_off + 4 + 12 * 10, struct.pack(order + "H", 0x2003)), profile)
            invoke_dex, _, _, _ = dex_fixture(order, b"038", call_sites=True)
            text = inspect(invoke_dex, profile)
            assert "call_sites[0]" in text and "method_handles[0]" in text
            reject(replace(invoke_dex, 4, b"037"), profile)

        jvm, pool_end = jvm_fixture()
        text = inspect(jvm, "jvm_class")
        for token in ("constant_pool_count=0x11", "slots=0x2", "interfaces[0] class_index=0x10",
                      "fields[0]", "field_attributes[0]", "methods[0]", "method_attributes[0]",
                      "class_attributes[0]"):
            assert token in text
        inspect(replace(jvm, 4, b"\xff\xff"), "jvm_class")  # preview minor
        reject(replace(jvm, 4, b"\x00\x01"), "jvm_class")
        reject(replace(jvm, 6, b"\x00\x47"), "jvm_class")  # unrecognized major
        reject(replace(jvm, 11, b"\xff\xff"), "jvm_class")  # UTF-8 length
        reject(replace(jvm, 8, b"\x00\x0b"), "jvm_class")  # Long in last slot
        reject(replace(jvm, pool_end + 2, b"\x00\x11"), "jvm_class")  # this_class
        reject(replace(jvm, len(jvm) - 6, b"\xff\xff\xff\xff"), "jvm_class")
        reject(jvm[:-1], "jvm_class")
        reject(jvm + b"\x00", "jvm_class")

        # A FAT slice count of 45 looks like minor 0 / major 45.
        fat = struct.pack(">II", 0xcafebabe, 45)
        fat += b"".join(struct.pack(">5I", 0x0100000c, subtype, 908 + subtype, 1, 0)
                        for subtype in range(45))
        sample.write_bytes(fat + bytes(45))
        assert cli("inspect", sample).startswith("fat_macho ")


if __name__ == "__main__":
    main(sys.argv[1])
