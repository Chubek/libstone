"""Exercise schema-gated SSA verification through the public Dynamo driver."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def verify_cli(driver, example, scratch):
    env = os.environ.copy()
    env.pop("DYNAMO_HOST_BINARY", None)
    env.pop("DYNAMO_CONTRACT_VALIDATOR", None)
    project = scratch / "copied graphical SSA project"
    shutil.copytree(example, project)
    cwd = scratch / "unrelated working directory"
    cwd.mkdir()
    contracts = project / "contracts"
    diamond = contracts / "ssa.diamond.json"
    invalid = contracts / "ssa.invalid-dominance.json"
    obligation = contracts / "obligation.json"

    def run(*args, status=0, errors=()):
        proc = subprocess.run([driver, *args, project], cwd=cwd, env=env,
                              capture_output=True, text=True, timeout=30)
        assert proc.returncode == status, proc
        if errors:
            assert not proc.stdout, proc
            for error in errors:
                assert error in proc.stderr, proc
        else:
            assert not proc.stderr, proc
        return proc.stdout

    def ssa_report(output, valid):
        report = json.loads(output)
        assert set(report) == {"kind", "name", "engine", "valid", "diagnostics"}, report
        assert report["kind"] == "ssa-program" and report["name"] == "gssa", report
        assert report["engine"] == "firestone/libir/SimpleSSAGraph", report
        assert report["valid"] is valid, report
        diagnostics = report["diagnostics"]
        assert isinstance(diagnostics, list), report
        assert bool(diagnostics) == (not valid), report
        for diagnostic in diagnostics:
            assert {"code", "message"} <= diagnostic.keys() <= {
                "code", "message", "block", "instruction"
            }, diagnostic
            for key in ("code", "message"):
                assert isinstance(diagnostic[key], str) and diagnostic[key], diagnostic
            if "block" in diagnostic:
                assert isinstance(diagnostic["block"], str) and diagnostic["block"], diagnostic
            if "instruction" in diagnostic:
                index = diagnostic["instruction"]
                assert type(index) is int and index >= 0, diagnostic
        return diagnostics

    assert "dynamo check: PASS:" in run("check")
    ssa_report(run("verify", "--program", os.path.relpath(diamond, cwd)), valid=True)
    diagnostics = ssa_report(run("verify", "--program", invalid, status=1), valid=False)
    # The return at index 0 in join uses a definition from only one arm.
    assert any(d["code"] == "dominance" and d.get("block") == "join"
               and d.get("instruction") == 0 for d in diagnostics), diagnostics

    original = diamond.read_bytes()
    malformed = json.loads(original)
    malformed["unexpected"] = True  # A closed program object cannot accept this key.
    diamond.write_text(json.dumps(malformed), encoding="utf-8")
    run("verify", "--program", diamond, status=1, errors=("contract validator reported",))
    diamond.write_bytes(original)

    # An otherwise valid program must not be selectable outside the project's
    # contracts directory, whether directly or via an in-project symlink.
    external = cwd / "contracts" / diamond.name
    external.parent.mkdir()
    external.write_bytes(original)
    scope_error = ("--program must select a JSON document",)
    run("verify", "--program", external.relative_to(cwd), status=1, errors=scope_error)
    link = contracts / "ssa.external.json"
    link.symlink_to(external)
    run("verify", "--program", link, status=1, errors=scope_error)
    link.unlink()

    # Being in contracts/ and passing the validator is insufficient: the
    # manifest must also declare the input.
    manifest = project / "Dynamo.toml"
    contents = manifest.read_text(encoding="utf-8")
    declared = 'documents = "contracts/*"'
    assert declared in contents, contents
    manifest.write_text(contents.replace(declared, 'documents = "contracts/obligation.json"'),
                        encoding="utf-8")
    run("verify", "--program", diamond, status=1, errors=("not declared by data_plane.documents",))
    manifest.write_text(contents, encoding="utf-8")

    run("verify", "--program", diamond, "--name", "proof.gssa", status=2,
        errors=("--program", "--name"))
    run("verify", "--program", diamond, "--contract", obligation, status=2,
        errors=("--program", "--contract"))

    proof = json.loads(run("verify", "--contract", obligation, "--name", "proof.gssa"))
    assert set(proof) == {"kind", "name", "result"}, proof
    assert proof["kind"] == "proof" and proof["name"] == "proof.gssa", proof
    assert proof["result"]["verdict"] == "proved", proof
    assert proof["result"]["engine"] == "headstone/SMTLIB2", proof


if __name__ == "__main__":
    # The invoked driver's path discovers build-tree companions; don't resolve
    # the driver symlink to its source-tree target.
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-ssa-cli-") as temp:
        verify_cli(driver, example, Path(temp))
