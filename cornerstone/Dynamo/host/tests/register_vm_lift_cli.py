"""Exercise schema-validated decoded register lifting through the public CLI."""

import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def run(driver, project, scratch):
    contracts = project / "contracts"

    def command(*args, status=0):
        proc = subprocess.run([driver, "verify", *args, project], cwd=scratch,
                              capture_output=True, text=True, timeout=20)
        assert proc.returncode == status, proc
        return proc

    def lift(name="register-program.json", *args, status=0):
        return command("--register-program", contracts / name, "--lift", *args, status=status)

    expected = json.loads((contracts / "ssa.lifted.json").read_text())
    result = lift()
    assert not result.stderr and json.loads(result.stdout) == expected, result
    assert json.loads(lift().stdout) == expected  # Deterministic labels and phi ordering.
    executed = lift("register-program.json", "--steps", "6")
    assert json.loads(executed.stdout) == expected, executed
    report = json.loads(executed.stderr)
    assert report["status"] == "returned" and report["value"] == 42 and report["steps"] == 6, report
    assert report["kind"] == "register-program" and report["engine"] == "firestone/libvm", report
    for steps in (0, 5):
        exhausted = lift("register-program.json", "--steps", str(steps), status=1)
        assert json.loads(exhausted.stdout) == expected, exhausted
        budget = json.loads(exhausted.stderr)
        assert budget["status"] == "budget_exhausted" and budget["steps"] == steps, budget
        assert "value" not in budget, budget

    for fixture in ("join-order", "multiple-returns", "boolean-phi", "dead-kinds"):
        lifted = lift("register-program." + fixture + ".json")
        program = json.loads(lifted.stdout)
        assert not lifted.stderr and program["protocol"] == "dynamo.ssa-program.v1", lifted
        assert program["parameters"] == [] and program["ir"] == "regvm", program

    for fixture, status, code in (("invalid-assignment", "invalid", "vm.uninitialized"),
                                  ("loop", "refused", "lift.cycle"),
                                  ("overflow", "refused", "vm.overflow")):
        proc = lift("register-program." + fixture + ".json", status=1)
        assert not proc.stdout, proc
        report = json.loads(proc.stderr)
        assert report["kind"] == "register-lift" and report["status"] == status, report
        assert any(d["code"] == code for d in report["diagnostics"]), report
        assert report["ssa_diagnostics"] == [], report

    # Every --lift combination is checked before invoking the host.
    source = contracts / "register-program.json"
    for option, value in (("--against", contracts / "ssa.lifted.json"), ("--rewrite", "rooted-dce")):
        proc = command("--register-program", source, "--lift", option, value, status=2)
        assert not proc.stdout and "not allowed with argument" in proc.stderr, proc
    for source_option in ("--program", "--stack-program", "--contract"):
        proc = command(source_option, source, "--lift", status=2)
        assert not proc.stdout and "--lift requires --register-program" in proc.stderr, proc
    proc = lift("register-program.json", "--steps", "-1", status=2)
    assert "--steps must be nonnegative" in proc.stderr, proc

    # Schema-valid unsupported operations still go through the VM checker.
    test = contracts / "register-program.test.json"
    data = json.loads(source.read_text())
    data["instructions"][0]["op"] = "load"
    test.write_text(json.dumps(data))
    unsupported = lift(test.name, status=1)
    report = json.loads(unsupported.stderr)
    assert report["status"] == "invalid" and report["diagnostics"][0]["code"] == "vm.semantics", report
    assert not unsupported.stdout
    # Malformed documents cannot reach the lifter through a schema bypass.
    data["extra"] = True
    test.write_text(json.dumps(data))
    malformed = lift(test.name, status=1)
    assert not malformed.stdout and "validation" in malformed.stderr, malformed
    test.unlink()
    # A valid JSON document outside data_plane.documents is also refused.
    undeclared = project / "outside.json"
    undeclared.write_bytes(source.read_bytes())
    proc = command("--register-program", undeclared, "--lift", status=1)
    assert not proc.stdout and "contracts/" in proc.stderr, proc

    # Save the emitted document in the declared data plane, then verify it via
    # the existing graphical SSA CLI. This also runs valijson on the output.
    (contracts / "ssa.generated.json").write_text(result.stdout)
    manifest = project / "Dynamo.toml"
    text = manifest.read_text().replace('kind = "register_vm"', 'kind = "graphical"')
    text = text.replace("facets/ir.regvm.lua", "facets/ir.ssa.lua")
    text = text.replace('analysis = ["facets/analysis.regvm.lua"]', "analysis = []")
    manifest.write_text(text)
    (project / "facets/ir.ssa.lua").write_text("return {name = 'regvm', kind = 'graphical'}\n")
    for name in ("ssa.lifted.json", "ssa.generated.json"):
        verified = command("--program", contracts / name)
        assert json.loads(verified.stdout)["valid"] and not verified.stderr, verified


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-register-lift-") as temp:
        scratch = Path(temp)
        project = scratch / "register project"
        shutil.copytree(example, project)
        run(driver, project, scratch)
