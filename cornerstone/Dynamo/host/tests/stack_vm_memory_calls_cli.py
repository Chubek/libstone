"""Check schema validation, bounded stack cells/calls and source diagnostics through CLI."""

import copy
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(driver, example, scratch):
    project = scratch / "stack memory and calls"
    shutil.copytree(example, project)
    contract = project / "contracts/stack-program.json"
    original = json.loads(contract.read_text())

    def write(data):
        contract.write_text(json.dumps(data))

    def command(*args, status=0):
        proc = subprocess.run([driver, *args, project], cwd=scratch,
                              capture_output=True, text=True, timeout=20)
        assert proc.returncode == status, proc
        return proc

    def verify(*args, status=0):
        proc = command("verify", "--stack-program", contract, *args, status=status)
        assert not proc.stderr, proc
        report = json.loads(proc.stdout)
        assert report["kind"] == "stack-program" and report["engine"] == "firestone/libvm", report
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
        report = verify("--steps", "16")
        assert report["status"] == "returned" and report["value"] == 82 and report["steps"] == 16, report
    data = copy.deepcopy(original)
    data["functions"][0]["name"] = "function0"
    data["instructions"][2]["callee"] = "function0"
    write(data)
    assert verify("--steps", "16")["value"] == 82  # Names may contain 'u' and '0'.
    write(original)
    for steps in range(16):
        report = verify("--steps", str(steps), status=1)
        assert report["status"] == "budget_exhausted" and report["steps"] == steps, report
        assert "value" not in report and report["valid"], report
    data = copy.deepcopy(original)
    data["functions"][0]["instructions"][0]["cell"] = 1
    failure(data, "invalid", "vm.cell", 0, "increment")
    data = copy.deepcopy(original)
    data["memory"] = []
    failure(data, "invalid", "vm.cell", 3)
    data = copy.deepcopy(original)
    data["call_depth"] = 2
    failure(data, "trapped", "vm.call.limit", 5, "increment", 16)
    data = copy.deepcopy(original)
    data["memory"] = [2**31 - 1]
    failure(data, "trapped", "vm.overflow", 2, "increment", 16)
    data = copy.deepcopy(original)
    data["functions"][1]["instructions"] = [
        {"op": "cload", "cell": 0}, {"op": "ipop"}, {"op": "ireturn"}]
    failure(data, "invalid", "vm.stack.underflow", 2, "read")
    data = copy.deepcopy(original)
    data["instructions"][2]["callee"] = "native"
    failure(data, "invalid", "vm.call", 2)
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
        proc = command("verify", "--stack-program", contract, status=1)
        assert not proc.stdout and "validation" in proc.stderr, proc
    # An out-of-range cell literal is refused before the host runs. (The C++
    # parser also rejects it independently of the schema; see the unit test.)
    data = copy.deepcopy(original)
    data["memory"] = [2**31]
    write(data)
    proc = command("verify", "--stack-program", contract, status=1)
    assert not proc.stdout and "validation" in proc.stderr, proc
    # Cumulative source size is checked by the host, including unused functions.
    data = copy.deepcopy(original)
    data["functions"][1]["instructions"] = [{"op": "ijump", "targets": [0]}] * 4096
    write(data)
    proc = command("verify", "--stack-program", contract, status=1)
    assert not proc.stdout and "cumulative limit of 4096 instructions" in proc.stderr, proc
    write(original)
    proc = command("verify", "--stack-program", contract, "--lift", status=2)
    assert not proc.stdout and "--lift requires --register-program" in proc.stderr, proc

    # No declaration grants access to native functions or arbitrary host memory.
    profile = project / "facets/ir.stackcell.lua"
    profile.write_text(profile.read_text().replace('semantics = "i32.call"', 'semantics = "native.call"'))
    failure(original, "invalid", "vm.semantics", 2)


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-stack-memory-calls-") as temp:
        run(driver, example, Path(temp))
