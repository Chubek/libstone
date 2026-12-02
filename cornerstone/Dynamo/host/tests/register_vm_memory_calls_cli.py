"""Check schema validation, bounded memory/calls and source diagnostics through CLI."""

import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(driver, example, scratch):
    project = scratch / "memory and calls"
    shutil.copytree(example, project)
    contract = project / "contracts/register-program.json"
    original = json.loads(contract.read_text())

    def write(data):
        contract.write_text(json.dumps(data))

    def command(*args, status=0):
        proc = subprocess.run([driver, *args, project], cwd=scratch,
                              capture_output=True, text=True, timeout=20)
        assert proc.returncode == status, proc
        return proc

    def verify(*args, status=0):
        proc = command("verify", "--register-program", contract, *args, status=status)
        assert not proc.stderr, proc
        report = json.loads(proc.stdout)
        assert report["kind"] == "register-program" and report["engine"] == "firestone/libvm", report
        return report

    def failure(data, status, code, index, function=None, steps=None):
        write(data)
        args = [] if steps is None else ["--steps", str(steps)]
        report = verify(*args, status=1)
        assert report["status"] == status and "value" not in report and "steps" not in report, report
        assert any(d["code"] == code and d.get("instruction") == index and d.get("function") == function
                   for d in report["diagnostics"]), report

    assert "PASS" in command("check").stdout
    assert verify()["status"] == "verified"
    for _ in range(2):
        report = verify("--steps", "13")
        assert report["status"] == "returned" and report["value"] == 82 and report["steps"] == 13, report
    data = copy.deepcopy(original)
    data["functions"][0]["name"] = "function0"
    data["instructions"][1]["callee"] = "function0"
    write(data)
    assert verify("--steps", "13")["value"] == 82  # Names may contain 'u' and '0'.
    write(original)
    for steps in range(13):
        report = verify("--steps", str(steps), status=1)
        assert report["status"] == "budget_exhausted" and report["steps"] == steps, report
        assert "value" not in report and report["valid"], report
    data = copy.deepcopy(original)
    data["functions"][0]["instructions"][0]["cell"] = 1
    failure(data, "invalid", "vm.cell", 0, "increment")
    data = copy.deepcopy(original)
    data["memory"] = []
    failure(data, "invalid", "vm.cell", 2)
    data = copy.deepcopy(original)
    data["call_depth"] = 2
    failure(data, "trapped", "vm.call.limit", 4, "increment", 13)
    data = copy.deepcopy(original)
    data["memory"] = [2**63 - 1]
    failure(data, "trapped", "vm.overflow", 2, "increment", 13)
    data = copy.deepcopy(original)
    data["functions"][1]["instructions"][1]["args"] = [7]
    failure(data, "invalid", "vm.uninitialized", 1, "read")
    data = copy.deepcopy(original)
    data["instructions"][1]["callee"] = "native"
    failure(data, "invalid", "vm.call", 1)
    data = copy.deepcopy(original)
    data["functions"][1]["name"] = "increment"
    failure(data, "invalid", "vm.function", None)
    # Field shape, types and bounds are schema checked before the host runs.
    for key, value in (("memory", [None]), ("memory", [True]),
                       ("memory", [0] * 1025), ("call_depth", 0), ("call_depth", 65),
                       ("functions", original["functions"] * 16), ("extra", True)):
        data = copy.deepcopy(original)
        data[key] = value
        write(data)
        proc = command("verify", "--register-program", contract, status=1)
        assert not proc.stdout and "validation" in proc.stderr, proc
    # Valijson's numeric bounds can round at the i64 boundary. The host must
    # reject an out-of-range JSON integer even if schema validation accepts it.
    data = copy.deepcopy(original)
    data["memory"] = [2**63]
    write(data)
    proc = command("verify", "--register-program", contract, status=1)
    assert not proc.stdout and "signed 64-bit JSON integers" in proc.stderr, proc
    # Cumulative source size is checked by the host, including unused functions.
    data = copy.deepcopy(original)
    data["functions"][1]["instructions"] = [{"op": "jump", "targets": [0]}] * 4096
    write(data)
    proc = command("verify", "--register-program", contract, status=1)
    assert not proc.stdout and "cumulative limit of 4096 instructions" in proc.stderr, proc
    write(original)
    proc = command("verify", "--register-program", contract, "--lift", status=1)
    assert not proc.stdout, proc
    report = json.loads(proc.stderr)
    assert report["status"] == "refused" and report["diagnostics"][0]["code"] == "lift.unsupported", report

    # No declaration grants access to native functions or arbitrary host memory.
    profile = project / "facets/ir.cellvm.lua"
    profile.write_text(profile.read_text().replace('call = "i64.call"', 'call = "native.call"'))
    failure(original, "invalid", "vm.semantics", 1)


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-memory-calls-") as temp:
        run(driver, example, Path(temp))
