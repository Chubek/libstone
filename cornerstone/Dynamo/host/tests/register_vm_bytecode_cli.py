"""Check DRVM v1 byte sources against the existing JSON VM/lifting CLI."""

import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile


def encode(program):
    opcodes = {"const": 1, "add": 2, "sub": 3, "eq": 4, "jump": 5, "branch": 6, "ret": 7}
    instructions = program["instructions"]
    result = struct.pack("<4sHHIHH", b"DRVM", 1, 16, len(instructions), 24, 0)
    for inst in instructions:
        args = inst.get("args", [])
        targets = inst.get("targets", [])
        result += struct.pack("<BBHHHIIq", opcodes[inst["op"]], 0, inst.get("dst", 0xffff),
                              *(args + [0xffff] * (2 - len(args))),
                              *(targets + [0xffffffff] * (2 - len(targets))), inst.get("imm", 0))
    return result


def run(driver, example, scratch):
    project = scratch / "register project"
    shutil.copytree(example, project)
    contracts = project / "contracts"
    binary = scratch / "source bytes.drvm"  # Deliberately outside the project/data plane.

    def command(*args, status=0, selected=project):
        proc = subprocess.run([driver, "verify", *map(str, args), selected], cwd=scratch,
                              capture_output=True, text=True, timeout=20)
        assert proc.returncode == status, proc
        return proc

    def bytecode(payload, *args, status=0):
        binary.write_bytes(payload)
        return command("--register-bytecode", binary.name, *args, status=status)

    for fixture in ("", ".join-order", ".multiple-returns", ".boolean-phi", ".dead-kinds"):
        path = contracts / ("register-program" + fixture + ".json")
        payload = encode(json.loads(path.read_text()))
        json_lift = command("--register-program", path, "--lift")
        lifted = bytecode(payload, "--lift")
        assert not lifted.stderr and lifted.stdout == json_lift.stdout, lifted
        verified = bytecode(payload)
        assert json.loads(verified.stdout)["status"] == "verified" and not verified.stderr, verified
        executed = bytecode(payload, "--steps", 32)
        json_run = command("--register-program", path, "--steps", 32)
        assert json.loads(executed.stdout) == json.loads(json_run.stdout), executed
        budgeted = bytecode(payload, "--lift", "--steps", 0, status=1)
        assert budgeted.stdout == lifted.stdout, budgeted
        report = json.loads(budgeted.stderr)
        assert report["status"] == "budget_exhausted" and report["steps"] == 0 and "value" not in report, report
        if fixture == "":
            checked = bytecode(payload, "--lift", "--steps", 6)
            assert checked.stdout == lifted.stdout and json.loads(checked.stderr)["value"] == 42, checked
            assert json.loads(lifted.stdout) == json.loads((contracts / "ssa.lifted.json").read_text())
            # Keep an emitted document to check through the graphical CLI later.
            (contracts / "ssa.bytecode.json").write_text(lifted.stdout)

    for fixture, state, code in (("loop", "refused", "lift.cycle"),
                                  ("overflow", "refused", "vm.overflow"),
                                  ("invalid-assignment", "invalid", "vm.uninitialized")):
        path = contracts / ("register-program." + fixture + ".json")
        payload = encode(json.loads(path.read_text()))
        proc = bytecode(payload, "--lift", status=1)
        report = json.loads(proc.stderr)
        assert not proc.stdout and report["status"] == state, proc
        assert any(d["code"] == code for d in report["diagnostics"]), report
        json_run = command("--register-program", path, "--steps", 10, status=1)
        executed = bytecode(payload, "--steps", 10, status=1)
        assert json.loads(json_run.stdout) == json.loads(executed.stdout), executed

    source = json.loads((contracts / "register-program.json").read_text())
    payload = encode(source)
    # The driver and host both accept the exact byte cap, including execution.
    largest = {"instructions": [{"op": "const", "dst": 0, "imm": 123}] * 4095 +
                                [{"op": "ret", "args": [0]}]}
    maximum = encode(largest)
    assert len(maximum) == 98320
    result = bytecode(maximum, "--steps", 4096)
    report = json.loads(result.stdout)
    assert report["status"] == "returned" and report["value"] == 123 and report["steps"] == 4096, result
    for value in (-(2**63), 2**63 - 1):
        edge = {"instructions": [{"op": "const", "dst": 0, "imm": value}, {"op": "ret", "args": [0]}]}
        result = bytecode(encode(edge), "--lift", "--steps", 2)
        assert json.loads(result.stderr)["value"] == value, result
        assert json.loads(result.stdout)["blocks"][0]["instructions"][0]["args"][0]["imm"] == value, result
    for bad in (b"", b"DRVM", payload[:-1], payload + b"\0", b"ELF\0" + payload[4:]):
        proc = bytecode(bad, "--lift", status=1)
        assert not proc.stdout and "register bytecode" in proc.stderr, proc
    # Header/version/record validation is active through the public entry point.
    for offset, value, message in ((4, 2, "version"), (6, 8, "header size"),
                                   (14, 1, "reserved"), (16, 255, "opcode"),
                                   (17, 1, "reserved"), (20, 0, "unused register")):
        bad = bytearray(payload)
        bad[offset] = value
        proc = bytecode(bad, status=1)
        assert not proc.stdout and message in proc.stderr and f"byte {offset}" in proc.stderr, proc
    proc = bytecode(b"\0" * (16 + 4096 * 24 + 1), status=1)
    assert not proc.stdout and "98320 bytes" in proc.stderr, proc
    missing = command("--register-bytecode", scratch / "missing", status=1)
    assert not missing.stdout and "No such file" in missing.stderr, missing

    for option in ("--register-program", "--stack-program", "--program", "--contract"):
        proc = command("--register-bytecode", binary, option, contracts / "register-program.json", status=2)
        assert not proc.stdout and "not allowed with argument" in proc.stderr, proc
    for option, value in (("--against", contracts / "ssa.lifted.json"), ("--rewrite", "rooted-dce"),
                           ("--invariants", contracts / "ssa.lifted.json")):
        proc = command("--register-bytecode", binary, "--lift", option, value, status=2)
        assert not proc.stdout and "not allowed with argument" in proc.stderr, proc
        proc = command("--register-bytecode", binary, option, value, status=2)
        assert not proc.stdout and "requires --program" in proc.stderr, proc
    proc = command("--register-bytecode", binary, "--name", "analysis", status=2)
    assert "--name cannot be used" in proc.stderr, proc
    proc = command("--register-bytecode", binary, "--steps", -1, status=2)
    assert "--steps must be nonnegative" in proc.stderr, proc

    # Direct private-host requests cannot bypass the binary length/hex checks.
    request = {"protocol": "dynamo.host/v1", "name": "regvm", "kind": "register_vm",
               "control": {"path": "ir.regvm.lua", "text": (project / "facets/ir.regvm.lua").read_text()},
               "facets": []}
    for snapshot in ("x0", "f", "AA", "00" * (16 + 4096 * 24 + 1)):
        request["program"] = snapshot
        proc = subprocess.run([driver.parent / "dynamo-host", "lift-register-bytecode"],
                              input=json.dumps(request), capture_output=True, text=True, timeout=20)
        assert proc.returncode == 1 and not proc.stdout and "snapshot must" in proc.stderr, proc

    # The binary source does not bypass project/contract validation.
    bad_contract = contracts / "register-program.bad.json"
    bad_contract.write_text('{"protocol": "dynamo.register-program.v1", "unexpected": true}')
    proc = bytecode(payload, status=1)
    assert not proc.stdout and "validation" in proc.stderr, proc
    bad_contract.unlink()

    # Bytecode output is accepted by the existing schema and SSA verifier.
    manifest = project / "Dynamo.toml"
    text = manifest.read_text().replace('kind = "register_vm"', 'kind = "graphical"')
    text = text.replace("facets/ir.regvm.lua", "facets/ir.ssa.lua")
    text = text.replace('analysis = ["facets/analysis.regvm.lua"]', "analysis = []")
    manifest.write_text(text)
    (project / "facets/ir.ssa.lua").write_text("return {name = 'regvm', kind = 'graphical'}\n")
    verified = command("--program", contracts / "ssa.bytecode.json")
    assert json.loads(verified.stdout)["valid"] and not verified.stderr, verified
    proc = bytecode(payload, status=1)
    assert not proc.stdout and "register_vm model" in proc.stderr, proc


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-register-bytecode-") as temp:
        run(driver, example, Path(temp))
