#!/usr/bin/env python3
"""Run with: python3 -B Tests/chicken_logic.py HENPECK SML_PARSER [HENCHECK]"""

from pathlib import Path
import subprocess
import sys
import tempfile


henpeck, parser, *checkers = map(Path, sys.argv[1:])
replay_command = [checkers[0]] if checkers else [henpeck, "replay", "--details"]
root = Path(__file__).resolve().parents[1]
runtime = root / "ChickenML/chickenml.py"
logic = root / "Stdlib/ChickenLogic.sml"
corpus = root / "Stdlib/ChickenLogic.hen"


def run(*args, ok=True):
    result = subprocess.run(args, capture_output=True, text=True, timeout=60)
    if (result.returncode == 0) != ok:
        raise AssertionError((result.args, result.returncode, result.stdout, result.stderr))
    return result.stdout


def check(source, out, *, script=logic, intuitionistic=True, ok=True):
    policy = ["--intuitionistic"] if intuitionistic else []
    return run(henpeck, "check", *policy, "--chicken", "logic", runtime, parser,
               script, "--out", out, source, ok=ok)


def replay(out, theorem, claim):
    theory = out / f"{theorem}.fst"
    proof = out / f"{theorem}.fsp"
    status, actual, *_ = run(*replay_command, "--no-classical", theory, proof).splitlines()
    assert status.startswith("CHECKED:"), status
    assert actual.removeprefix("Judgment: ") == claim, (theorem, actual, claim)


def claims(report):
    return dict(line.removeprefix("CHECKED ").split(": ", 1)
                for line in report.splitlines() if line.startswith("CHECKED "))


with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    out = path / "corpus"
    checked = claims(check(corpus, out))
    assert set(checked) == {
        "compound_assumption", "mixed_introductions", "nested_injections",
        "negation_from_false", "case_transport", "case_after_injection",
    }, checked
    for theorem, claim in checked.items():
        replay(out, theorem, claim)

    again = path / "again"
    check(corpus, again)
    for artifact in out.iterdir():
        assert artifact.read_bytes() == (again / artifact.name).read_bytes(), artifact

    # Reuse the public API from a caller's own source in a HOL theory.
    # The custom finisher leaves an open goal until an injection is used.
    custom = path / "custom.sml"
    custom.write_bytes(logic.read_bytes() + b"""
val main = logicSearch 0 (fn remaining =>
    if remaining = 1 then Henpeck.noop else logicLeaf) 1
""")
    source = path / "custom.hen"
    source.write_text("""theory Custom : HOL {
    theorem injection : forall p:Bool, forall q:Bool, p -> (q || p)
    proof { intro p; intro q; intro hp; logic; }
}""", encoding="utf-8")
    custom_out = path / "custom"
    checked = claims(check(source, custom_out, script=custom, intuitionistic=False))
    replay(custom_out, "injection", checked["injection"])

    # Wrong theory and trailing proof bytes must fail in the independent checker.
    proof = out / "case_transport.fsp"
    run(*replay_command, "--no-classical", custom_out / "injection.fst", proof, ok=False)
    malformed = path / "trailing.fsp"
    malformed.write_bytes(proof.read_bytes() + b"trailing")
    run(*replay_command, "--no-classical", out / "case_transport.fst", malformed, ok=False)

    rejected = path / "rejected"
    source.write_text("""theory Invalid : IHOL {
    theorem false_implication : forall p:Bool, p -> false
    proof { logic; }
}""", encoding="utf-8")
    check(source, rejected, ok=False)
    assert not rejected.exists()

    # With no rounds and no injections this goal is left incomplete.
    source.write_text("""theory Bounds : IHOL {
    theorem identity : forall p:Bool, p -> p
    proof { logic; }
}""", encoding="utf-8")
    custom.write_bytes(logic.read_bytes() + b"\nval main = logicDirect (0, 0)\n")
    check(source, rejected, script=custom, ok=False)
    assert not rejected.exists()

    # The API clips oversized numeric inputs before emitting its native plan.
    custom.write_bytes(logic.read_bytes() + b"\nval main = logicConstructive (1000, 1000)\n")
    plan = run(sys.executable, "-B", runtime, "--parser", parser, "--plan", custom)
    assert plan.startswith("CHICKENML-PLAN/1\n")
    assert {line for line in plan.splitlines() if line.startswith("repeat ")} == {"repeat 16"}
    assert len(plan.splitlines()) < 4096
    out = path / "clipped"
    checked = claims(check(source, out, script=custom))
    replay(out, "identity", checked["identity"])

print("ChickenLogic IHOL/HOL, exact certificate replay, bounds, and rejection tests passed")
