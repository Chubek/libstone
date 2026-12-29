#!/usr/bin/env python3
"""Check generated packages against independent executable consumers."""
import argparse
import json
from pathlib import Path
import random
import subprocess
import sys

def run(args, source=None, good=True):
    p = subprocess.run([str(x) for x in args], input=source, text=True,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
    if good and p.returncode:
        raise AssertionError((args, source, p.returncode, p.stderr))
    if not good and p.returncode == 0:
        raise AssertionError(("accepted invalid source", args, source, p.stdout))
    return p.stdout

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("out", type=Path)
    parser.add_argument("repo", type=Path)
    parser.add_argument("--tria", type=Path)
    parser.add_argument("--model-test", type=Path)
    parser.add_argument("--shiba", type=Path)
    parser.add_argument("--quoin-test", type=Path)
    parser.add_argument("--quoinlatex", type=Path)
    parser.add_argument("--hencheck", type=Path)
    a = parser.parse_args()
    dsl, cc, tex = (a.out / n for n in ("dsl", "cc", "tex"))
    neotmg = ["perl", a.repo / "cornerstone/NeoTMG/bin/neotmg"]
    tmg = neotmg + ["translate", cc / "grammar.nt", "--full"]
    py = [sys.executable, dsl / "run.py"]
    tria = [a.tria] if a.tria else None
    shiba = [a.shiba, "--manifest", cc / "profile.yaml", "--require-checked"] if a.shiba else None
    run(["perl", a.repo / "cornerstone/ASDL/scripts/asdl.pl", "--check", dsl / "Arithmetic.asdl"])
    report = json.loads(run(neotmg + ["grammar-check", cc / "grammar.nt"]))
    assert not report["diagnostics"], report
    for files in (dsl, cc):
        evidence = json.loads((files / "evidence.json").read_text())
        assert evidence["open_obligations"] and evidence["laws"][0]["status"] == "CHECKED"
        assert evidence["policy"] == {"allow_classical": True, "allowed_axioms": []}
        if a.hencheck:
            run([a.hencheck, files / "theory.fst", files / evidence["laws"][0]["certificate"]])
    positive = [
        ("True()", True), ("False()", False), ("And(True(),Not(False()))", True),
        ("BoolValue(false)", False), ("NaturalEq(S(N(4)),N(5))", True),
        ("Eq(Lit(-12),Add(Neg(Lit(2)),Lit(-10)))", True),
        ("Eq(Lit(100000000000000000000000000000000),Lit(100000000000000000000000000000000))", True),
        ("Eq(Lit(123),Lit(124))", False)]
    rng = random.Random(20261229)
    for _ in range(32):
        x,y,z = [rng.randrange(-100000,100000) for _ in range(3)]
        n = x + y*z
        offset = rng.randrange(2)
        positive.append((f"Eq(Add(Lit({x}),Mul(Lit({y}),Lit({z}))),Lit({n+offset}))", not offset))
    for syntax,value in positive:
        noisy = "\t"+syntax.replace(",",", ").replace("("," (").replace(")",") ")+"\n"
        assert json.loads(run(py,noisy)) is value
        canonical = run(tmg,noisy).strip()
        assert canonical == syntax, canonical
        assert run(py+["--canonical"],noisy) == canonical+"\n"
        # Both independent parser engines accept the same sorted syntax.
        if tria:
            run(tria+[noisy,cc / "grammar.tria"])
        if shiba:
            run(shiba,noisy)
    malformed=["", "True", "True() trailing", "True()False()",
               "Eq(True(),Lit(1))", "Eq(Lit(-0),Lit(0))",
               "Eq(Lit(01),Lit(1))", "NaturalEq(N(-1),N(1))",
               "BoolValue(1)", "Not(True(),False())", "Unknown()",
               "Eq(Add(Lit(1)),Lit(1))", "NaturalEq(N(1 2),N(12))",
               "Eq(Lit(+1),Lit(1))", "BoolValue(truefalse)"]
    for source in malformed:
        run(py,source,False)
        run(py+["--canonical"],source,False)
        assert not run(tmg,source,False), source
        if tria: run(tria+[source,cc / "grammar.tria"],good=False)
        if shiba: run(shiba,source,False)
    bounded = [sys.executable, a.out/"bounded/run.py"]
    nested = "Not("*9+"True()"+")"*9
    assert run(bounded+["--canonical"],nested) == nested+"\n"
    run(bounded+["--canonical"],"Not("+nested+")",False)
    overflow = "Eq(Mul(Lit(16),Lit(16)),Lit(0))"
    assert run(bounded+["--canonical"],overflow) == overflow+"\n"
    run(bounded,overflow,False)
    run(bounded+["--canonical"],"Eq(Lit(256),Lit(0))",False)
    run(py+["--unknown"],"True()",False)
    axiom = a.out/"axiom"
    for path in (axiom/"evidence.json",axiom/"proof-index.json"):
        index = json.loads(path.read_text())
        assert index["foundation"] == "HOL.classical.1"
        assert index["policy"] == {"allow_classical": False,
                                   "allowed_axioms": ["A.x_$","permitted_but_unused"]}
        assert index["laws"][0]["axioms"] == ["A.x_$"]
        assert index["laws"][0]["status"] == "AXIOM_DEPENDENT"
    assert json.loads(run([sys.executable,a.out/"synthesized/run.py"],"Plus(12,34)")) == 46
    if a.hencheck:
        law = index["laws"][0]
        replay = [a.hencheck, axiom/"theory.fst", axiom/law["certificate"]]
        run(replay,good=False)
        flags = ["--no-classical"]
        for name in index["policy"]["allowed_axioms"]:
            flags.extend(("--allow-axiom",name))
        assert "AXIOM_DEPENDENT" in run(replay[:1]+flags+replay[1:])
        run([a.hencheck,a.out/"synthesized/theory.fst",a.out/"synthesized/synthesized.fsp"])
        run([a.hencheck,"--dtt",a.out/"constructive/zero_witness.fsd"])
    if a.model_test: run([a.model_test,cc/"grammar.tria",cc/"model.lua"])
    if a.quoin_test: run([a.quoin_test,tex/"proof.tex",a.out/"axiom/proof.tex"])
    if a.quoinlatex:
        html = run([a.quoinlatex,"-f","html","-o","-",tex/"proof-portable.tex"])
        assert "literal_exact" in html and "Convert" in html
    print(f"{len(positive)} valid and {len(malformed)} invalid generated language cases passed")
if __name__ == "__main__":
    main()
