"""Exercise proof-only discharge through the public Dynamo driver."""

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
    project = scratch / "graphical SSA project"
    shutil.copytree(example, project)
    contracts = project / "contracts"
    obligation = contracts / "obligation.json"

    def run(*args, cwd=project, status=0, error=None):
        proc = subprocess.run([driver, *args], cwd=cwd, env=env,
                              capture_output=True, text=True)
        assert proc.returncode == status, proc
        if error is not None:
            assert error in proc.stderr, proc
            assert not proc.stdout, proc
        else:
            assert not proc.stderr, proc
        return proc.stdout

    def verdict(output, expected, name="proof.gssa"):
        report = json.loads(output)
        assert set(report) == {"kind", "name", "result"}, report
        assert report["kind"] == "proof" and report["name"] == name, report
        result = report["result"]
        assert set(result) == {"verdict", "discharge", "detail", "engine"}, report
        assert result["verdict"] == expected and result["engine"] == "headstone/SMTLIB2", report
        assert result["discharge"] and json.loads(result["detail"])["reason"], report
        return report

    reference = Path(run("doc", "--output-dir", scratch / "reference").strip())
    assert reference.name == "gssa_generated.md"
    markdown = reference.read_text(encoding="utf-8")
    for declaration in ("GSSA.Node", "GSSA.Edge", "single_assignment", "may_trap"):
        assert declaration in markdown, markdown

    proof = verdict(run("verify", "--contract", "contracts/obligation.json"), "proved")
    assert proof == json.loads(run("facet", "proof", "--run", "--contract", obligation))
    assert proof == verdict(run("verify", "--contract", obligation, "--name", "proof.gssa",
                                project, cwd=scratch), "proved")
    run("verify", status=2, error="--contract")
    run("verify", "--contract", obligation, "--name", "absent",
        status=1, error="no proof facet named 'absent'")
    run("facet", "proof", "--run", "--contract", obligation, "--name", "absent",
        status=1, error="no proof facet named 'absent'")

    original = obligation.read_text(encoding="utf-8")
    data = json.loads(original)

    def write_obligation(**changes):
        obligation.write_text(json.dumps(dict(data, **changes)), encoding="utf-8")

    disproved = verdict(run("verify", "--contract", contracts / "obligation.disproved.json",
                            status=1), "disproved")
    assert json.loads(disproved["result"]["detail"])["model"], disproved
    write_obligation(logic="QF_AX", smt="(set-logic QF_AX)\n(check-sat)\n")
    verdict(run("verify", "--contract", obligation, status=1), "unknown")
    write_obligation(assumptions=["declared but not discharged"])
    verdict(run("verify", "--contract", obligation, status=1), "trusted assumption")
    write_obligation(unrecognized=True)
    run("verify", "--contract", obligation, status=1, error="contract validator reported")
    obligation.write_text(original, encoding="utf-8")

    run("verify", "--contract", contracts / "certificate.json", status=1,
        error="must be a dynamo.obligation.v1 proof obligation")
    run("verify", "--contract", contracts / "obligation.schema.json", status=1,
        error="must select a JSON document")
    external = scratch / obligation.name
    shutil.copyfile(obligation, external)
    run("verify", "--contract", external, status=1, error="must select a JSON document")
    (contracts / "obligation.external.json").symlink_to(external)
    run("verify", "--contract", contracts / "obligation.external.json", status=1,
        error="must select a JSON document")
    (contracts / "obligation.external.json").unlink()

    manifest = project / "Dynamo.toml"
    text = manifest.read_text(encoding="utf-8")
    manifest.write_text(text.replace('documents = "contracts/*"',
                                     'documents = "contracts/certificate.json"'), encoding="utf-8")
    run("verify", "--contract", obligation, status=1, error="not declared by data_plane.documents")

    proof_profile = 'proof = ["facets/proof.gssa.lua"]'
    manifest.write_text(text.replace(proof_profile, "proof = []"), encoding="utf-8")
    run("verify", "--contract", obligation, status=1, error="no proof facet")

    shutil.copyfile(project / "facets/proof.gssa.lua", project / "facets/second-proof.lua")
    manifest.write_text(text.replace(proof_profile,
                                     'proof = ["facets/proof.gssa.lua", "facets/second-proof.lua"]'),
                        encoding="utf-8")
    run("verify", "--contract", obligation, status=1, error="multiple proof facets; select one with --name")
    verdict(run("verify", "--contract", obligation, "--name", "second-proof"), "proved", "second-proof")


if __name__ == "__main__":
    # Keep the invoked driver's basename/path (it discovers companions beside
    # the build-tree symlink, not beside the driver source).
    driver, example = (Path(arg).absolute() for arg in sys.argv[1:])
    with tempfile.TemporaryDirectory(prefix="dynamo-verify-") as temp:
        verify_cli(driver, example, Path(temp))
