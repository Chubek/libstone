"""Check DSVM v1 byte sources against the existing JSON stack-VM CLI."""

import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile


OPCODES = {"iconst": 1, "iadd": 2, "isub": 3, "idup": 4, "iswap": 5, "ipop": 6,
           "ijump": 7, "ibranchz": 8, "ibranchnz": 9, "ireturn": 10}


def encode(program):
    instructions = program["instructions"]
    result = struct.pack("<4sHHIHH", b"DSVM", 1, 16, len(instructions), 12, 0)
    for inst in instructions:
        targets = inst.get("targets", [])
        result += struct.pack("<BBHHHi", OPCODES[inst["op"]], 0,
                              *(targets + [0xffff] * (2 - len(targets))), 0,
                              inst.get("imm", 0))
    return result


def run(driver, example, scratch):
    project = scratch / "stack bytecode project"
    shutil.copytree(example, project)
    contracts = project / "contracts"
    binary = scratch / "source bytes.dsvm"  # Deliberately outside the project/data plane.

    def command(*args, status=0, selected=project):
        proc = subprocess.run([driver, "verify", *map(str, args), selected], cwd=scratch,
                              capture_output=True, text=True, timeout=20)
        assert proc.returncode == status, proc
        return proc

    def bytecode(payload, *args, status=0):
        binary.write_bytes(payload)
        return command("--stack-bytecode", binary.name, *args, status=status)

    for fixture, steps in (("", 4), (".branch", 10), (".loop", 19), (".infinite", 12)):
        path = contracts / ("stack-program" + fixture + ".json")
        payload = encode(json.loads(path.read_text()))
        json_verify = command("--stack-program", path)
        verified = bytecode(payload)
        assert not verified.stderr and json.loads(verified.stdout) == json.loads(json_verify.stdout), verified
        executed = bytecode(payload, "--steps", steps, status=0 if fixture != ".infinite" else 1)
        json_run = command("--stack-program", path, "--steps", steps,
                           status=0 if fixture != ".infinite" else 1)
        assert json.loads(executed.stdout) == json.loads(json_run.stdout), executed
        if fixture == "":
            assert json.loads(executed.stdout)["value"] == 42, executed

    root = json.loads((contracts / "stack-program.json").read_text())
    payload = encode(root)
    # The driver and host both accept the exact byte cap, including execution.
    largest = {"instructions": [{"op": "ijump", "targets": [4094]}] * 4094 +
                               [{"op": "iconst", "imm": 123}, {"op": "ireturn"}]}
    maximum = encode(largest)
    assert len(maximum) == 49168
    result = bytecode(maximum, "--steps", 3)
    report = json.loads(result.stdout)
    assert report["status"] == "returned" and report["value"] == 123 and report["steps"] == 3, result
    for value in (-(2**31), 2**31 - 1):
        edge = {"instructions": [{"op": "iconst", "imm": value}, {"op": "ireturn"}]}
        report = json.loads(bytecode(encode(edge), "--steps", 2).stdout)
        assert report["value"] == value, report

    for bad in (b"", b"DSVM", payload[:-1], payload + b"\0", b"ELF\0" + payload[4:]):
        proc = bytecode(bad, status=1)
        assert not proc.stdout and "stack bytecode" in proc.stderr, proc
    # Header/version/record validation is active through the public entry point.
    for offset, value, message in ((4, 2, "version"), (6, 8, "header size"),
                                   (12, 24, "record size"), (14, 1, "reserved"),
                                   (16, 255, "opcode"), (17, 1, "reserved"),
                                   (18, 0, "unused target")):
        bad = bytearray(payload)
        bad[offset] = value
        proc = bytecode(bad, status=1)
        assert not proc.stdout and message in proc.stderr and f"byte {offset}" in proc.stderr, proc
    proc = bytecode(b"\0" * (16 + 4096 * 12 + 1), status=1)
    assert not proc.stdout and "49168 bytes" in proc.stderr, proc
    missing = command("--stack-bytecode", scratch / "missing", status=1)
    assert not missing.stdout and "No such file" in missing.stderr, missing

    for option in ("--stack-program", "--register-program", "--program", "--contract"):
        proc = command("--stack-bytecode", binary, option, contracts / "stack-program.json", status=2)
        assert not proc.stdout and "not allowed with argument" in proc.stderr, proc
    for option in ("--against", "--rewrite", "--invariants"):
        value = "rooted-dce" if option == "--rewrite" else contracts / "stack-program.json"
        proc = command("--stack-bytecode", binary, option, value, status=2)
        assert not proc.stdout and "requires --program" in proc.stderr, proc
    proc = command("--stack-bytecode", binary, "--lift", status=2)
    assert not proc.stdout and "--lift requires --register-program" in proc.stderr, proc
    proc = command("--stack-bytecode", binary, "--name", "analysis", status=2)
    assert "--name cannot be used" in proc.stderr, proc
    proc = command("--stack-bytecode", binary, "--steps", -1, status=2)
    assert "--steps must be nonnegative" in proc.stderr, proc

    # Direct private-host requests cannot bypass the binary length/hex checks.
    request = {"protocol": "dynamo.host/v1", "name": "stackvm", "kind": "stack_vm",
               "control": {"path": "ir.stackvm.lua", "text": (project / "facets/ir.stackvm.lua").read_text()},
               "facets": []}
    for snapshot in ("x0", "f", "AA", "00" * (16 + 4096 * 12 + 1)):
        request["program"] = snapshot
        proc = subprocess.run([driver.parent / "dynamo-host", "verify-stack-bytecode"],
                              input=json.dumps(request), capture_output=True, text=True, timeout=20)
        assert proc.returncode == 1 and not proc.stdout and "snapshot must" in proc.stderr, proc

    # The binary source does not bypass project/contract validation.
    bad_contract = contracts / "stack-program.bad.json"
    bad_contract.write_text('{"protocol": "dynamo.stack-program.v1", "unexpected": true}')
    proc = bytecode(payload, status=1)
    assert not proc.stdout and "validation" in proc.stderr, proc
    bad_contract.unlink()

    # Decoding needs an explicit stack_vm model and unambiguous bindings.
    manifest = project / "Dynamo.toml"
    text = manifest.read_text().replace('kind = "stack_vm"', 'kind = "graphical"')
    text = text.replace("facets/ir.stackvm.lua", "facets/ir.ssa.lua")
    text = text.replace('analysis = ["facets/analysis.stackvm.lua"]', "analysis = []")
    manifest.write_text(text)
    (project / "facets/ir.ssa.lua").write_text("return {name = 'stackvm', kind = 'graphical'}\n")
    proc = bytecode(payload, status=1)
    assert not proc.stdout and "stack_vm model" in proc.stderr, proc
    manifest.write_text(manifest.read_text().replace('kind = "graphical"', 'kind = "stack_vm"')
                        .replace("facets/ir.ssa.lua", "facets/ir.stackvm.lua"))
    profile = project / "facets/ir.stackvm.lua"
    profile.write_text(profile.read_text().replace('semantics = "i32.sub.checked"',
                                                   'semantics = "i32.native"'))
    proc = bytecode(payload, status=1)
    assert not proc.stdout and "missing semantic binding" in proc.stderr, proc


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-stack-bytecode-") as temp:
        run(driver, example, Path(temp))
