#!/usr/bin/env python3
from pathlib import Path
import subprocess
import sys
import tempfile

exe, root, parser = sys.argv[1], Path(sys.argv[2]), sys.argv[3]


def run(*args, ok=True):
    result = subprocess.run([exe, *args], capture_output=True, text=True, timeout=60)
    if (result.returncode == 0) != ok:
        raise AssertionError((result.stdout, result.stderr))
    return result


with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    source = path / "ml.hen"
    source.write_text("theory ML:HOL { theorem id:forall p:Bool,p->p proof {intro p; ml;} }")
    script = path / "user tactics; example.sml"
    script.write_bytes((root / "ChickenML/examples/tactics.sml").read_bytes())
    proofs = path / "proofs"
    run("check", "--chicken", "ml", root / "ChickenML/chickenml.py", parser, script,
        "--out", proofs, source)
    run("replay", proofs / "id.fst", proofs / "id.fsp")

    plan = path / "ml.plan"
    plan.write_text("CHICKENML-PLAN/1\nthenAll\nintro\nassumption\n")
    plan_proofs = path / "plan-proofs"
    run("check", "--chicken-plan", "ml", plan, "--out", plan_proofs, source)
    run("replay", plan_proofs / "id.fst", plan_proofs / "id.fsp")

    case_source = path / "swap.hen"
    case_source.write_text(
        "theory ML:IHOL { theorem swap:forall p:Bool,forall q:Bool,(p||q)->(q||p) "
        "proof {intro p; intro q; intro h; ml;} }"
    )
    case_script = path / "cases.sml"
    case_script.write_text(
        "val main = Henpeck.cases "
        "(Henpeck.thenAll (Henpeck.right, Henpeck.assumption), "
        "Henpeck.thenAll (Henpeck.left, Henpeck.assumption))"
    )
    case_proofs = path / "case-proofs"
    run("check", "--intuitionistic", "--chicken", "ml", root / "ChickenML/chickenml.py", parser, case_script,
        "--out", case_proofs, case_source)
    run("replay", "--no-classical", case_proofs / "swap.fst", case_proofs / "swap.fsp")

    rejected = path / "rejected"
    source.write_text("theory ML:HOL { theorem bad:forall p:Bool,p->false proof {intro p; ml;} }")
    run("check", "--chicken-plan", "ml", plan, "--out", rejected, source, ok=False)
    assert not rejected.exists()
    for bad_plan, diagnostic in (
        (b"CHICKENML-PLAN/1\nthenAll\nintro\nassumption\nnoop\n", "trailing ChickenML plan bytes"),
        ((proofs / "id.fsp").read_bytes(), "ChickenML plan version mismatch"),
    ):
        plan.write_bytes(bad_plan)
        result = run("check", "--chicken-plan", "ml", plan, "--out", rejected, source, ok=False)
        assert diagnostic in result.stderr, result.stderr
        assert not rejected.exists()
print("ChickenML CLI proof, independent replay, and rejection tests passed")
