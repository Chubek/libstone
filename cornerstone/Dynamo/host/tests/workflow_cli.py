"""Run the linear example's independent CLI workflows from an unrelated CWD."""

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


KERNEL_ENV = "DYNAMO_BLACKSTONE_KERNEL_DIR"


def workflow(driver, example, scratch):
    env = os.environ.copy()
    for key in ("DYNAMO_HOST_BINARY", "DYNAMO_CONTRACT_VALIDATOR", KERNEL_ENV):
        env.pop(key, None)
    cwd = scratch / "unrelated working directory"
    cwd.mkdir()
    # The rewrite must find the real checkout kernels via the project, not CWD.
    assert not any((base / "blackstone/kernels").is_dir() for base in (cwd, *cwd.parents))
    contracts = example / "contracts"
    output = scratch / "generated artifacts"

    def run(*args, project=example, kernel_dir=None, error=None):
        run_env = env if kernel_dir is None else dict(env, **{KERNEL_ENV: str(kernel_dir)})
        proc = subprocess.run([driver, *args, project], cwd=cwd, env=run_env,
                              capture_output=True, text=True, timeout=30)
        if error is not None:
            assert proc.returncode == 1 and not proc.stdout and error in proc.stderr, proc
        else:
            assert proc.returncode == 0 and not proc.stderr, proc
        return proc.stdout.strip()

    def result(text, kind):
        report = json.loads(text)
        assert set(report) == {"kind", "name", "result"}, report
        assert report["kind"] == kind and report["name"] == f"{kind}.threeaddr", report
        return report["result"]

    check = run("check")
    assert check.splitlines()[0] == f"dynamo check: PASS: {example}", check
    for document in ("constants", "grammar", "obligation", "rewrites"):
        assert f"valid   {document}.json ({document}.schema.json)" in check, check

    header = Path(run("build", "--output-dir", output))
    assert header == output / "threeaddr_generated.h", header
    generated = header.read_text(encoding="utf-8")
    for symbol in ("operations", "build_operation", "verify_operation"):
        assert f"dynamo_generated_threeaddr_{symbol}(" in generated, header
    assert '"add"' in generated and '"ThreeAddr.Value"' in generated, header

    listing = json.loads(run("facet", "rewrite", "--name", "rewrite.threeaddr"))
    assert listing == [{
        "kind": "rewrite", "name": "rewrite.threeaddr", "ir": "threeaddr",
        "form": "linear", "source": "facets/rewrite.threeaddr.lua",
    }], listing
    rewrite_args = ("facet", "rewrite", "--run", "--contract")
    rewrite_contract = contracts / "rewrites.json"
    rewrite = result(run(*rewrite_args, rewrite_contract), "rewrite")
    assert rewrite["status"] == "applied" and rewrite["changed"] is True, rewrite
    assert rewrite["engine"].startswith("blackstone "), rewrite
    assert rewrite["engine"].endswith("kernels=[add_zero]"), rewrite
    assert rewrite["output"] == [
        {"op": "const", "result": 1, "operands": [{"imm": 5}]},
        {"op": "copy", "result": 2, "operands": [{"value": 1}]},
        {"op": "ret", "operands": [{"value": 2}]},
    ], rewrite
    # The contract wins over the environment. If the selected explicit path is
    # invalid, it must fail rather than falling back to an available setting.
    missing = scratch / "missing kernels"
    assert result(run(*rewrite_args, rewrite_contract, kernel_dir=missing), "rewrite") == rewrite
    alternate = scratch / "alternate-rewrite.json"
    data = json.loads(rewrite_contract.read_text(encoding="utf-8"))
    del data["kernels"]
    alternate.write_text(json.dumps(data), encoding="utf-8")
    run(*rewrite_args, alternate, error="must select a JSON document")
    project = scratch / "copied example"
    shutil.copytree(example, project)
    alternate = project / "contracts/rewrites.alternate.json"
    alternate.write_text(json.dumps(data), encoding="utf-8")
    kernel_dir = example.parents[3] / "blackstone/kernels"
    assert result(run(*rewrite_args, alternate, project=project, kernel_dir=kernel_dir),
                  "rewrite") == rewrite
    data["kernels"] = str(missing)
    alternate.write_text(json.dumps(data), encoding="utf-8")
    run(*rewrite_args, alternate, project=project, kernel_dir=kernel_dir,
        error=f"blackstone kernels directory '{missing}' does not exist")
    data["unexpected"] = True
    alternate.write_text(json.dumps(data), encoding="utf-8")
    run(*rewrite_args, alternate, project=project, error="contract validator reported")

    proof = result(run("verify", "--contract", contracts / "obligation.json"), "proof")
    assert proof["verdict"] == "proved" and proof["engine"] == "headstone/SMTLIB2", proof
    assert "QF_BV" in proof["discharge"], proof
    assert json.loads(proof["detail"])["reason"] == "negated goal unsatisfiable", proof

    reference = Path(run("doc", "--output-dir", output))
    assert reference == output / "threeaddr_generated.md", reference
    markdown = reference.read_text(encoding="utf-8")
    assert markdown.startswith("# IR: `threeaddr`") and str(example) not in markdown, markdown
    assert "`add(dst, a, b) -> ThreeAddr.Value`" in markdown, markdown
    for kind in ("analysis", "rewrite", "proof", "synthesis"):
        assert f"`{kind}.threeaddr`" in markdown, markdown

    analysis = result(run("facet", "analysis", "--run", "--contract",
                          contracts / "constants.json"), "analysis")
    assert analysis["status"] == "complete" and "wetstone::df::sccp" in analysis["engine"], analysis
    assert analysis["facts"]["facts"] == [
        {"value": "r0", "kind": "constant", "constant": 2},
        {"value": "r1", "kind": "constant", "constant": 40},
        {"value": "r2", "kind": "top"},
        {"value": "r3", "kind": "bottom"},
    ], analysis
    synthesis = result(run("facet", "synthesis", "--run", "--contract",
                           contracts / "grammar.json"), "synthesis")
    assert synthesis["verification"] == "proved" and synthesis["engine"] == "headstone/SMTLIB2", synthesis
    assert "solver returned unsat" in synthesis["detail"], synthesis
    assert synthesis["candidate"] == {
        "program": "add(x, 1)", "expression": "(bvadd x (_ bv1 8))", "instruction_count": 1,
    }, synthesis


if __name__ == "__main__":
    driver, example = map(Path, sys.argv[1:])
    # Don't resolve the driver symlink; it finds its companions next to the invoked path.
    with tempfile.TemporaryDirectory(prefix="dynamo-workflow-", dir="/tmp") as temp:
        workflow(driver.absolute(), example.resolve(strict=True), Path(temp).resolve())
