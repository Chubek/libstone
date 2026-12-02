"""Exercise project SSA invariants and their data-plane schema through the CLI."""

import copy
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def test(driver, example, scratch):
    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    project = scratch / "graphical project"
    shutil.copytree(example, project)
    cwd = scratch / "unrelated directory"
    cwd.mkdir()
    contracts = project / "contracts"
    program = contracts / "ssa.diamond.json"
    contract = contracts / "invariants.diamond.json"
    fixture = json.loads(contract.read_text())

    def run(*args, status=0, error=None):
        proc = subprocess.run([driver, *map(str, args), project], cwd=cwd, env=env,
                              capture_output=True, text=True, timeout=30)
        assert proc.returncode == status, proc
        if error is not None:
            assert not proc.stdout and error in proc.stderr, proc
        else:
            assert not proc.stderr, proc
        return proc.stdout

    def verify(status=0):
        # Relative paths are interpreted from cwd, not the project root.
        return json.loads(run("verify", "--program", os.path.relpath(program, cwd),
                              "--invariants", os.path.relpath(contract, cwd), status=status))

    def write(document):
        contract.write_text(json.dumps(document), encoding="utf-8")

    assert "dynamo check: PASS:" in run("check")
    report = verify()
    assert set(report) == {"kind", "name", "invariants"}, report
    assert report["kind"] == "ssa-invariants" and report["name"] == "gssa", report
    assert len(report["invariants"]) == len(fixture["invariants"]) == 8, report
    for result, entry in zip(report["invariants"], fixture["invariants"]):
        assert set(result) == {"name", "kind", "status", "detail"}, result
        assert result["name"] == entry["name"] and result["kind"] == entry["kind"], result
        assert result["status"] == "satisfied" and result["detail"], result

    changed = copy.deepcopy(fixture)
    changed["invariants"][0]["params"]["value"] = 3
    changed["invariants"].append({"name": "unimplemented", "kind": "future_predicate"})
    write(changed)
    assert "PASS:" in run("check")  # Unknown predicates have a representable shape.
    results = verify(status=1)["invariants"]
    assert results[0]["status"] == "violated" and "4 blocks" in results[0]["detail"], results
    assert results[-1]["status"] == "unknown" and "unsupported" in results[-1]["detail"], results
    assert all(r["status"] == "satisfied" for r in results[1:-1]), results

    # Every closed object and all kind-specific parameter shapes reach valijson.
    malformed = []
    for key in ("protocol", "ir", "invariants"):
        changed = copy.deepcopy(fixture)
        del changed[key]
        malformed.append(changed)
    changed = copy.deepcopy(fixture)
    changed["unexpected"] = True
    malformed.append(changed)
    changed = copy.deepcopy(fixture)
    changed["protocol"] = "dynamo.invariants.v2"
    malformed.append(changed)
    for bad_entry in (
        {"name": "x", "kind": "max_blocks"},
        {"name": "x", "kind": "max_blocks", "params": {}},
        {"name": "x", "kind": "max_blocks", "params": {"value": -1}},
        {"name": "x", "kind": "max_blocks", "params": {"value": "4"}},
        {"name": "x", "kind": "max_blocks", "params": {"value": 4, "extra": 0}},
        {"name": "x", "kind": "every_value_used", "params": {"value": 4}},
        {"name": "x", "kind": "every_value_used", "extra": 0},
        {"name": "x", "kind": "future", "params": {"extra": 0}},
        {"name": "", "kind": "future"},
        {"name": "x", "kind": ""},
        {"name": "dominance", "kind": "future"},
    ):
        malformed.append({"protocol": "dynamo.invariants.v1", "ir": "gssa", "invariants": [bad_entry]})
    for document in malformed:
        write(document)
        assert "FAIL:" in run("check", status=1)
        run("verify", "--program", program, "--invariants", contract,
            status=1, error="contract validator reported")
    write(fixture)

    changed = copy.deepcopy(fixture)
    changed["ir"] = "other"
    write(changed)
    run("verify", "--program", program, "--invariants", contract, status=1, error="IR")
    duplicate = copy.deepcopy(fixture)
    duplicate["invariants"].append(duplicate["invariants"][0])
    write(duplicate)
    run("verify", "--program", program, "--invariants", contract, status=1, error="duplicate name")
    write(fixture)
    run("verify", "--program", contracts / "ssa.invalid-dominance.json", "--invariants", contract,
        status=1, error="SSA verification failed [dominance]")
    original_program = program.read_bytes()
    changed = json.loads(original_program)
    changed["unexpected"] = 0
    program.write_text(json.dumps(changed))
    run("verify", "--program", program, "--invariants", contract,
        status=1, error="contract validator reported")
    program.write_bytes(original_program)

    # Exact profile labels map to kinds. Missing and unsupported declarations fail.
    profile = project / "facets/ir.gssa.lua"
    original_profile = profile.read_text()
    profile.write_text(original_profile.replace('"single_assignment",', '"single_assignment", "project_budget",'))
    run("verify", "--program", program, "--invariants", contract,
        status=1, error="declared invariant 'project_budget'")
    run("verify", "--program", program, status=1, error="project_budget")
    changed = copy.deepcopy(fixture)
    changed["invariants"][0]["name"] = "project_budget"
    write(changed)
    assert verify()["invariants"][0]["status"] == "satisfied"
    changed["invariants"][0]["kind"] = "future_predicate"
    write(changed)
    assert verify(status=1)["invariants"][0]["status"] == "unknown"
    profile.write_text(original_profile)
    write(fixture)

    for flag, path in (("--invariants", contract), ("--program", program)):
        manifest = project / "Dynamo.toml"
        original_manifest = manifest.read_text()
        selected = 'contracts/ssa.*.json' if flag == "--invariants" else 'contracts/invariants.*.json'
        manifest.write_text(original_manifest.replace('documents = "contracts/*"', f'documents = "{selected}"'))
        run("verify", "--program", program, "--invariants", contract,
            status=1, error=f"{flag} is not declared by data_plane.documents")
        manifest.write_text(original_manifest)
        external = cwd / path.name
        external.write_bytes(path.read_bytes())
        args = ["verify", "--program", program, "--invariants", contract]
        args[args.index(flag) + 1] = external
        run(*args, status=1, error=f"{flag} must select a JSON document")
        link = contracts / ("invariants.external.json" if flag == "--invariants" else "ssa.external.json")
        link.symlink_to(external)
        args[args.index(flag) + 1] = link
        run(*args, status=1, error=f"{flag} must select a JSON document")
        link.unlink()

    for option, value in (("--against", program), ("--rewrite", "rooted-dce")):
        run("verify", "--program", program, "--invariants", contract, option, value,
            status=2, error="not allowed with argument")
    run("verify", "--contract", contracts / "obligation.json", "--invariants", contract,
        status=2, error="--invariants requires --program")
    run("verify", "--stack-program", program, "--invariants", contract,
        status=2, error="--invariants requires --program")
    run("verify", "--program", program, "--invariants", contract, "--name", "proof.gssa",
        status=2, error="--name cannot be used")
    run("verify", "--program", program, "--invariants", contracts / "obligation.json",
        status=1, error="--invariants must be a dynamo.invariants.v1")
    run("verify", "--program", contract, "--invariants", contract,
        status=1, error="--program must be a dynamo.ssa-program.v1")
    write({"protocol": "dynamo.invariants.v1", "ir": "gssa", "invariants": []})
    assert verify()["invariants"] == []
    write(fixture)
    assert "PASS:" in run("check")


if __name__ == "__main__":
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-invariants-") as temp:
        test(driver, example, Path(temp))
