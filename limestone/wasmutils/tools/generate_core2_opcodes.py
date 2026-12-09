#!/usr/bin/env python3
"""Generate the Core 2.0 opcode include from a local instruction index."""

import argparse
from collections import Counter
import hashlib
from html.parser import HTMLParser
from pathlib import Path
import re
import tempfile


SPEC = "https://www.w3.org/TR/2025/CRD-wasm-core-2-20250616/"
SHA256 = "e15693addb533d01add85bb4fb80a80796eb6107bb1e5530032f28209031869e"
INDEX = Path(__file__).resolve().with_name("core2-opcodes.tsv")
NAME = re.compile(r"[a-z][a-z0-9_.]*")


class MathText(HTMLParser):
    def __init__(self, font):
        super().__init__()
        self.font = font
        self.spans = []
        self.text = []

    def handle_starttag(self, tag, attrs):
        if tag == "span":
            self.spans.append(self.font in dict(attrs).get("class", "").split())

    def handle_endtag(self, tag):
        if tag == "span" and self.spans:
            self.spans.pop()

    def handle_data(self, data):
        if any(self.spans):
            self.text.append(data)


def math_text(cell, font):
    parser = MathText(font)
    parser.feed(cell)
    parser.close()
    return "".join(parser.text)


def immediate(byte, ext):
    if byte == 0xFC:
        if ext < 8:
            return "none"
        if ext in (8, 10, 11):
            return {8: "index_zero", 10: "zero_zero", 11: "zero"}[ext]
        return "index_pair" if ext in (12, 14) else "index"
    if byte == 0xFD:
        if ext < 0x0C or ext in (0x5C, 0x5D):
            return "memory"
        if ext in (0x0C, 0x0D):
            return "vector_bytes"
        if 0x15 <= ext <= 0x22:
            return "lane"
        if 0x54 <= ext <= 0x5B:
            return "memory_lane"
        return "none"
    if 0x28 <= byte <= 0x3E:
        return "memory"
    if byte in (0x0C, 0x0D, 0x10, 0xD2) or 0x20 <= byte <= 0x26:
        return "index"
    if 0x02 <= byte <= 0x04:
        return "block"
    if 0x41 <= byte <= 0x44:
        return ("i32", "i64", "f32", "f64")[byte - 0x41]
    return {0x0E: "branch_table", 0x11: "index_pair", 0x1C: "types",
            0x3F: "zero", 0x40: "zero", 0xD0: "ref_type"}.get(byte, "none")


def extract_spec(html):
    heading = html.index('id="a8-index-of-instructions"')
    start = html.index("<tbody>", heading)
    end = html.index("</table>", start)
    ops = {}
    for row in html[start:end].split("<tr")[1:]:
        cells = row.split("<td")[1:3]
        if len(cells) != 2:
            raise ValueError("unexpected row layout in instruction index")
        name = math_text(cells[0], "mathsf")
        if not name:  # Reserved rows have no mnemonic.
            continue
        name = re.sub(r"^((?:[if](?:8|16|32|64)x(?:2|4|8|16)|[if](?:32|64)|v128))(?=[a-z])",
                      r"\1.", name)
        name = re.sub(r"(\.const)([if](?:32|64)|v128)$", r"\1", name)
        if not NAME.fullmatch(name):
            raise ValueError(f"invalid mnemonic: {name}")
        opcode = math_text(cells[1], "mathtt")
        if not re.fullmatch(r"(?:0x[0-9A-F]{2}){1,3}", opcode):
            raise ValueError(f"invalid opcode: {opcode}")
        first, *leb = bytes.fromhex(opcode.replace("0x", " "))
        if (first in (0xFC, 0xFD)) != bool(leb):
            raise ValueError(f"unexpected opcode prefix: {opcode}")
        if leb and (leb[-1] >= 0x80 or (len(leb) > 1 and leb[-1] == 0)
                    or any(b < 0x80 for b in leb[:-1])):
            raise ValueError(f"noncanonical extension in index: {opcode}")
        ext = sum((b & 0x7F) << (7 * i) for i, b in enumerate(leb))
        if (first, ext) in ops:
            raise ValueError(f"duplicate opcode: {opcode}")
        ops[first, ext] = name

    return ops


def validate(ops):
    groups = Counter(b if b in (0xFC, 0xFD) else 0 for b, _ in ops)
    if groups != {0: 183, 0xFC: 18, 0xFD: 236}:
        raise ValueError(f"unexpected Core 2.0 opcode counts: {groups}")
    duplicates = {name: n for name, n in Counter(ops.values()).items() if n > 1}
    if duplicates != {"select": 2}:
        raise ValueError(f"unexpected duplicate mnemonics: {duplicates}")



def parse_index(text):
    ops = {}
    for lineno, line in enumerate(text.splitlines(), 1):
        if line.startswith("#") or not line:
            continue
        fields = line.split("\t")
        if (len(fields) != 3 or not re.fullmatch(r"[0-9a-f]{2}", fields[0])
                or not re.fullmatch(r"[0-9a-f]{2}", fields[1])
                or not NAME.fullmatch(fields[2])):
            raise ValueError(f"invalid instruction index row {lineno}")
        b, ext = (int(field, 16) for field in fields[:2])
        if (ext and b not in (0xFC, 0xFD)) or (b, ext) in ops:
            raise ValueError(f"unexpected extension or duplicate opcode on row {lineno}")
        ops[b, ext] = fields[2]
    return ops


def render_index(ops):
    return (
        "# WebAssembly Core 2.0 instruction index (Appendix A.8).\n"
        f"# {SPEC}#index-instr\n"
        "# Opcode byte (hex)\tDecoded extension (hex; 00 when absent)\tMnemonic\n"
        + "".join(f"{b:02x}\t{ext:02x}\t{name}\n"
                  for (b, ext), name in sorted(ops.items()))
    )


def render_include(ops):
    return (
        "// Generated by tools/generate_core2_opcodes.py; do not edit.\n"
        f"// {SPEC}#index-instr\n"
        "// Immediate formats follow sections 5.2 and 5.4.\n"
        + "".join(f'    {{{{0x{b:02x}, 0x{ext:02x}}}, "{name}", Format::{immediate(b, ext)}}},\n'
                  for (b, ext), name in sorted(ops.items()))
    )


def write_output(path, data, check):
    data = data.encode("ascii")
    if check:
        if path.read_bytes() != data:
            raise ValueError(f"{path} is not up to date")
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    # Publish atomically. Replace even if identical so dependency timestamps
    # settle after an edit that does not change the generated bytes.
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        pending = Path(tmp.name)
        try:
            tmp.write(data)
            tmp.close()
            pending.replace(path)
        finally:
            pending.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__, epilog=f"Source: {SPEC}")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path, help="write the generated C++ include")
    mode.add_argument("--refresh-index", type=Path, metavar="SPEC_HTML",
                      help="extract the input index from a local copy of the pinned W3C HTML")
    parser.add_argument("--index", type=Path, default=INDEX, help="instruction index path")
    parser.add_argument("--check", action="store_true", help="compare instead of writing")
    args = parser.parse_args()
    try:
        if args.refresh_index:
            html = args.refresh_index.read_bytes()
            if hashlib.sha256(html).hexdigest() != SHA256:
                raise ValueError("HTML does not match the pinned Core 2.0 document")
            ops = extract_spec(html.decode("utf-8"))
            validate(ops)
            write_output(args.index, render_index(ops), args.check)
        else:
            ops = parse_index(args.index.read_text(encoding="ascii"))
            validate(ops)
            write_output(args.output, render_include(ops), args.check)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
