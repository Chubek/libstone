#!/usr/bin/env python3
from pathlib import Path
import subprocess
import sys
import tempfile

exe,root=sys.argv[1],Path(sys.argv[2])
def run(*args,ok=True):
    p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True,timeout=60)
    if (p.returncode==0)!=ok:
        raise AssertionError((p.args,p.returncode,p.stdout,p.stderr))
    return p.stdout
with tempfile.TemporaryDirectory() as tmp:
    t=Path(tmp)
    catalog=run("algorithms")
    assert "Tactics: sequent,sequent_classical,lk\n" in catalog
    assert "SDK: <Algorithms/Synthesis/Synthesis.hpp>\n" in catalog
    assert "Portfolio tactic: algorithm_solve\n" in catalog
    run("algorithms",root/"Stdlib/Algorithms.hen",ok=False)
    lk_source=t/"lk.hen"
    lk_source.write_text("""theory Witnesses : HOL {
        sort U;
        constant P : U -> Bool;
        theorem compound : forall g:(U -> U), forall x:U, (forall v:U, P(v)) -> P(g(x))
        proof { lk; }
    }""")
    run("check","--out",t/"lk",lk_source)
    assert "CHECKED" in run("replay",t/"lk/compound.fst",t/"lk/compound.fsp")
    # Native frontend, export exact snapshots, independent replay.
    assert "checked 8 theorem(s)" in run("check","--out",t/"hol",root/"Stdlib/Logic.hen",root/"Stdlib/Arithmetic.hen")
    assert "CHECKED" in run("replay",t/"hol/identity.fst",t/"hol/identity.fsp")
    details=run("replay","--details",t/"hol/identity.fst",t/"hol/identity.fsp")
    assert "Judgment:" in details and "Declared axioms used: none" in details
    run("replay",t/"hol/twice_def.fst",t/"hol/identity.fsp",ok=False)
    assert "rendered 1 checked" in run("tex","--out",t/"tex",t/"hol/identity.fst",t/"hol/identity.fsp")
    assert "identity" in (t/"tex/proof-portable.tex").read_text()
    axiom_source=t/"axiom.hen"
    axiom_source.write_text("theory Test : HOL { axiom A : false; theorem assumed : false proof { axiom A; } }")
    run("check","--allow-axiom","A","--out",t/"axiom",axiom_source)
    theory,proof=t/"axiom/assumed.fst",t/"axiom/assumed.fsp"
    rejected=run("replay","--details",theory,proof,ok=False)
    assert "Judgment:" not in rejected
    details=run("replay","--details","--allow-axiom","A",theory,proof)
    assert "Declared axioms used: A\n" in details
    classical_source=t/"classical.hen"
    classical_source.write_text(
        "theory Classical : HOL { theorem excluded : forall p:Bool, p || !p proof { intro p; dpll; } }")
    run("check","--out",t/"classical",classical_source)
    theory,proof=t/"classical/excluded.fst",t/"classical/excluded.fsp"
    run("tex","--out",t/"classical-tex",theory,proof)
    run("tex","--no-classical","--out",t/"restricted-tex",theory,proof,ok=False)
    assert not (t/"restricted-tex").exists()
    run("dependent","--out",t/"dtt",root/"Stdlib/Dependent.hdt")
    assert run("witness",t/"dtt/natWitness.fsd").strip()=="3"
    run("dtt-tex","--out",t/"dtt-tex",t/"dtt/natWitness.fsd")
    assert "CHECKED" in run("normalize","--out",t/"normal",t/"dtt/next.fsd")
    assert "CHECKED" in run("dtt",t/"normal/value.fsd")
    assert "CHECKED" in run("dtt",t/"normal/identity.fsd")
    run("normalize","--out",t/"bad-normal",t/"dtt/next.fsd",t/"dtt/natWitness.fsd",ok=False)
    assert not (t/"bad-normal").exists()
    projection_source=t/"projection.hdt"
    projection_source.write_text("""theory Projection : DTT {
        theorem boxed : sigma(n:Nat,pi(k:Nat,Nat)) =
            pair(sigma(n:Nat,pi(k:Nat,Nat)),3,lam(k:Nat,succ(k)));
        theorem three : Nat = 3;
        theorem four : Nat = 4;
    }""")
    run("dependent","--out",t/"projection",projection_source)
    run("normalize","--out",t/"selected",t/"projection/boxed.fsd","--snd",t/"projection/three.fsd")
    assert (t/"selected/value.fsd").read_bytes()==(t/"projection/four.fsd").read_bytes()
    assert "CHECKED" in run("dtt",t/"selected/identity.fsd")
    run("normalize","--out",t/"bad-projection",t/"dtt/next.fsd","--fst",ok=False)
    assert not (t/"bad-projection").exists()
    assert "CHECKED" in run("synth","--height","3","--out",t/"synth",root/"Stdlib/Synthesis.sl")
    assert "CHECKED" in run("replay",t/"synth/candidate.fst",t/"synth/candidate.fsp")
    run("dependent","--out",t/"ind",root/"Stdlib/Indexed.hdt")
    assert "CHECKED FHI1" in run("dtt",t/"ind/two.fhi")
    run("generate","--out",t/"language",root/"Stdlib/Arithmetic.hlang")
    assert (t/"language/DSLGen/Arithmetic.asdl").is_file()
    assert (t/"language/CCLog/grammar.nt").is_file()
    assert "Bool 1" in run("eval",root/"Stdlib/Arithmetic.hlang","Eq(Add(Lit(2),Lit(3)),Lit(5))")
    run("eval",root/"Stdlib/Arithmetic.hlang","Eq(Lit(3),Eq(Lit(1),Lit(1)))",ok=False)
    assert run("canonicalize",root/"Stdlib/Arithmetic.hlang"," Eq ( Lit(3), Lit ( 5 ) ) ")=="Eq(Lit(3),Lit(5))\n"
    run("canonicalize",root/"Stdlib/Arithmetic.hlang","Eq(Lit(3),Eq(Lit(1),Lit(1)))",ok=False)
    run("generate","--out",t/"language",root/"Stdlib/Arithmetic.hlang",ok=False)
print("CLI integration passed")
