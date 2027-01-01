#!/usr/bin/env python3
"""Assemble canonical P8BC, lower it to GAS, link it, and compare executions."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def run(*args, check=True):
    result = subprocess.run(args, capture_output=True, text=True, timeout=30)
    if check and result.returncode:
        raise AssertionError(f"{args} exited {result.returncode}:\n{result.stdout}{result.stderr}")
    return result


class Fixture:
    def __init__(self, args, directory):
        self.args = args
        self.root = Path(directory)

    def assemble(self, name, source):
        text = self.root / f"{name}.p8a"
        obj = text.with_suffix(".p8")
        text.write_text(source)
        run(self.args.p8code, "assemble", text, obj)
        return obj

    def link(self, obj, arity=0):
        asm = obj.with_suffix(".s")
        exe = obj.with_suffix(".exe")
        wrapper = obj.with_suffix(".c")
        run(self.args.native, obj, asm)
        formal = ", ".join(["uint64_t"] * arity) or "void"
        actual = ", ".join(f"strtoull(argv[{i}], NULL, 0)" for i in range(1, arity + 1))
        wrapper.write_text(f"""
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
extern uint64_t pascalp8_entry({formal});
int main(int argc, char **argv) {{
    if (argc != {arity + 1}) return 2;
    printf("%" PRIu64 "\\n", pascalp8_entry({actual}));
    return 0;
}}
""")
        run(self.args.cc, "-fPIE", "-pie", wrapper, asm, self.args.runtime, "-o", exe)
        return exe

    def compare(self, obj, exe, args=(), width=64):
        words = tuple(str(arg) for arg in args)
        interp = run(self.args.p8code, "run", obj, *words, check=False)
        native = run(exe, *words, check=False)
        assert interp.returncode == native.returncode, (obj, args, interp, native)
        if interp.returncode:
            assert interp.returncode == 1 and not native.stdout, (obj, args, interp, native)
            assert interp.stderr.split(": ", 1)[1] == native.stderr.split(": ", 1)[1], (obj, args, interp, native)
        else:
            value = interp.stdout.strip()
            bits = {"": 0, "false": 0, "true": 1}.get(value)
            if bits is None:
                bits = int(value) & ((1 << width) - 1)
            assert native.stdout == f"{bits}\n", (obj, args, interp, native)

    def reject(self, obj, message):
        output = self.root / "must-not-write.s"
        output.write_text("unchanged")
        result = run(self.args.native, obj, output, check=False)
        assert result.returncode == 1 and message in result.stderr, result
        assert not result.stdout and output.read_text() == "unchanged"
        result = run(self.args.native, obj, check=False)
        assert result.returncode == 1 and not result.stdout, result


def integer_cases(fixture):
    cases = []

    def add_case(code, vectors):
        cases.append(("\n".join(code), vectors))

    for type_id, width in enumerate((8, 8, 16, 16, 32, 32, 64, 64), 1):
        high, limit = 1 << (width - 1), (1 << width) - 1
        unary = ["LOD 0 0", f"CONV 8 {type_id} 1"]
        binary = unary + ["LOD 0 1", f"CONV 8 {type_id} 1"]
        finish = [f"CONV {type_id} 8 1", "RET"]
        for mode in range(3):
            for op, vectors in (
                ("ADD", [(high - 1, 1), (high, limit), (limit, 1), (21, 21)]),
                ("SUB", [(high, 1), (high - 1, limit), (0, 1), (43, 1)]),
                ("MUL", [(high, limit), (high, 2), (limit, limit), (0, limit), (limit, 0), (6, 7)]),
                ("DIV", [(high, limit), (7, 0), (limit - 6, 2), (84, 2)]),
            ):
                add_case(binary + [f"{op} {type_id} {mode}"] + finish, vectors)
            for op in ("NEG", "ABS", "INC", "DEC"):
                add_case(unary + [f"{op} {type_id} {mode}"] + finish,
                         [(high, 0), (high - 1, 0), (limit, 0), (0, 0)])
        add_case(binary + [f"REM {type_id}"] + finish,
                 [(high, limit), (7, 0), (limit - 6, 2), (85, 2)])
        for shift in (f"SHL {type_id}", f"SHR {type_id} 0", f"SHR {type_id} 1"):
            add_case(unary + ["LOD 0 1", "CONV 8 6 1", shift] + finish,
                     [(high | 3, n) for n in (1, width - 1, width, 64, 0xFFFFFFFF)])
        for predicate in range(6):
            add_case(binary + [f"CMP {type_id} {predicate}", "ORD 0", "CONV 7 8 1", "RET"],
                     [(high, 0), (0, high), (limit, limit)])
        add_case(binary + [f"BXOR {type_id}", f"BNOT {type_id}", "LOD 0 1",
                           f"CONV 8 {type_id} 1", f"BAND {type_id}", "LOD 0 0",
                           f"CONV 8 {type_id} 1", f"BOR {type_id}"] + finish,
                 [(high, 1), (limit - 4, limit), (high - 1, high)])
    for from_id, to_id in ((7, 1), (7, 2), (7, 8), (8, 1), (8, 7), (8, 2), (1, 7), (1, 8), (2, 7)):
        for mode in range(3):
            add_case(["LOD 0 0", f"CONV 8 {from_id} 1", f"CONV {from_id} {to_id} {mode}",
                      f"CONV {to_id} 8 1", "RET"],
                     [(value, 0) for value in (0, 127, 128, 255, 256, 1 << 63, (1 << 64) - 129, (1 << 64) - 1)])
    add_case(["LOD 0 0", "CONV 8 1 1", "CHK 1 0 1", "CONV 1 8 1", "RET"],
             [(value, 0) for value in (0, 1, 2, 248, 249)])
    add_case(["TRAP 4294967294"], [(0, 0)])

    # ArchML supports 256 symbols per module, including the entry and trap hook.
    for first in range(0, len(cases), 160):
        run_integer_cases(fixture, f"integers-{first}", cases[first:first + 160])


def run_integer_cases(fixture, name, cases):
    # Keep both operands live on the XJP edges. Stub blocks call separately
    # verified bodies so no test arithmetic runs in the generated C harness.
    cases_count = len(cases)
    dispatch_table = " ".join(str(i + 1) for i in range(cases_count + 1))
    asm = [".const 1 249", ".const 1 1", ".sig 3 5 8 8 1 8", ".sig 2 8 8 1 8",
           ".func 0 0 0", f".case {cases_count + 1} {dispatch_table}",
           ".block 0", "LOD 0 1", "LOD 0 2", "LOD 0 0", "XJP 0"]
    for i in range(cases_count):
        asm += [".block 2 8 8", f"CAL {i + 1} 0", "RET"]
    asm += [".block 2 8 8", "POP", "POP", "LDI 8 42", "RET", ".end"]
    for code, _ in cases:
        asm += [".func 1 0 0", ".block 0", code, ".end"]
    obj = fixture.assemble(name, "\n".join(asm))
    exe = fixture.link(obj, 3)
    for selector, (_, vectors) in enumerate(cases):
        for x, y in vectors:
            fixture.compare(obj, exe, (selector, x, y))
    fixture.compare(obj, exe, (0xFFFFFFFF, 0, 0))


def cfg_and_calls(fixture):
    obj = fixture.assemble("cfg", """
.sig 1 2 1 2
.sig 7 2 2 2 2 2 2 2 1 2
.sig 0 0
.func 0 0 1 2
.block 0
    LDI 2 3
    STR 0 1
    LOD 0 0
    LDI 2 42
    UJP 1
.block 2 2 2
    SWAP
    LDA 0 1
    LDA 0 1
    P.LOD 2
    DEC 2 0
    P.REPL 2
    POP
    LOD 0 1
    LDI 2 0
    CMP 2 1
    FJP 2 1
.block 2 2 2
    CAL 2 0
    LDI 2 2
    LDI 2 3
    LDI 2 4
    LDI 2 5
    LDI 2 6
    CAL 1 0
    RET
.end
.func 1 0 0
.block 0
    LOD 0 0
    LOD 0 1
    SUB 2 1
    LOD 0 6
    ADD 2 1
    RET
.end
.func 2 0 0
.block 0
    RET
.end
""")
    exe = fixture.link(obj, 1)
    for arg in (0, 20, 42, 255, 256):
        fixture.compare(obj, exe, (arg,), width=8)

    obj = fixture.assemble("entry_backedge", """
.sig 1 5 1 5
.func 0 0 0
.block 0
    LOD 0 0
    LDI 5 0
    CMP 5 0
    FJP 1 2
.block 0
    LOD 0 0
    DEC 5 0
    REPL 0 0
    POP
    UJP 0
.block 0
    LDI 5 -1
    RET
.end
""")
    fixture.compare(obj, fixture.link(obj, 1), (10,), width=32)

    obj = fixture.assemble("unit", ".sig 0 0\n.func 0 0 0\n.block 0\nNOP\nSTP\n.end\n")
    fixture.compare(obj, fixture.link(obj))
    bad = obj.with_name("unverified.p8")
    # Only the operandless NOP (0x00) becomes an operandless POP (0x06).
    encoded = bytearray(obj.read_bytes())
    assert encoded[-2] == 0
    encoded[-2] = 0x06
    bad.write_bytes(encoded)
    fixture.reject(bad, "stack underflow")
    bad.write_bytes(obj.read_bytes() + b"\0")
    fixture.reject(bad, "trailing object bytes")

    tail = fixture.assemble("tail", ".sig 0 0\n.func 0 0 0\n.block 0\nTAL 0 0\n.end\n")
    fixture.reject(tail, "unsupported native opcode TAL")

    record = fixture.assemble("record", """
.type record 0
.sig 0 0
.func 0 0 0
.block 0
    REC.NEW 9
    DROP 9
    STP
.end
""")
    fixture.reject(record, "unsupported native opcode REC.NEW")


def frontend(fixture):
    examples = Path(__file__).resolve().parents[1] / "examples"
    for name in ("arithmetic", "pascal"):
        obj = fixture.root / f"{name}.p8"
        run(fixture.args.frontend, "compile", examples / f"{name}.p8pas", obj)
        fixture.compare(obj, fixture.link(obj), width=32)
    source = fixture.root / "failed_assert.p8pas"
    source.write_text("program Guard: integer; begin assert(false); return 42 end.\n")
    obj = source.with_suffix(".p8")
    run(fixture.args.frontend, "compile", source, obj)
    fixture.compare(obj, fixture.link(obj), width=32)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("p8code", "native", "cc", "runtime"):
        parser.add_argument(f"--{name}", required=True)
    parser.add_argument("--frontend")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="pascalp8-native-") as directory:
        fixture = Fixture(args, directory)
        if args.frontend:
            frontend(fixture)
        else:
            cfg_and_calls(fixture)
            integer_cases(fixture)


if __name__ == "__main__":
    main()
