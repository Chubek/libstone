#!/usr/bin/env python3
"""Exercise all ProofGen origins through the actual CLI and generated program."""
import pathlib
import runpy
import subprocess
import sys
import tempfile

tool, henpeck, fixtures = [pathlib.Path(x).resolve() for x in sys.argv[1:]]
def run(*args, ok=True, executable=tool):
    result = subprocess.run([str(executable), *map(str,args)], text=True, capture_output=True, timeout=60)
    if (result.returncode == 0) != ok:
        raise AssertionError((args,result.returncode,result.stdout,result.stderr))
    return result.stdout

assert "proofgen" in run("proofgen","--help",executable=henpeck)
assert "x86-64" in run("targets")
with tempfile.TemporaryDirectory(prefix="proofgen-cli-") as temp:
    root=pathlib.Path(temp)
    ex=root/"extract"
    proof=fixtures/"successor.fsd"
    run("extract",proof,"--target","python","--out",ex,"--dag",fixtures/"passes.txt")
    bundle=ex/"proofgen.hppg"
    run("replay",bundle,"--source",proof,"--target","python","--artifacts",ex/"target")
    assert run("run",bundle,"41").strip()=="42"
    assert runpy.run_path(str(ex/"target/program.py"))["hp_entry"](41)==42
    artifact=ex/"target/program.py"
    original=artifact.read_bytes();artifact.write_bytes(original+b"\n")
    run("replay",bundle,ok=False)
    artifact.write_bytes(original)
    extraneous=ex/"target/empty"
    extraneous.mkdir()
    run("replay",bundle,ok=False)
    extraneous.rmdir()
    target=ex/"target"
    parked=target.rename(ex/"parked")
    target.symlink_to(ex/"dangling",target_is_directory=True)
    run("replay",bundle,ok=False)
    target.unlink()
    parked.rename(target)
    run("replay",bundle,"--target","rust",ok=False)
    run("replay",bundle,"--dag",fixtures/"passes.txt",ok=False)
    run("replay",bundle,"--target","rust","--target","python",ok=False)
    run("run",bundle,"41","--artifacts",target,ok=False)
    run("extract",proof,"--target","python","--out",ex,ok=False)
    assert artifact.read_bytes()==original
    hol=root/"hol"
    run("hol",fixtures/"increment.fst",fixtures/"increment.fsp","increment","--target","python","--out",hol)
    assert run("run",hol/"proofgen.hppg","-3").strip()=="-2"
    assert runpy.run_path(str(hol/"target/program.py"))["hp_entry"](-3)==-2
    run("hol",fixtures/"increment.fst",fixtures/"increment.fsp","different","--target","python","--out",root/"bad-hol",ok=False)
    synth=root/"synth"
    run("synth",fixtures/"joint.sl","--height","2","--target","python","--out",synth)
    assert run("run",synth/"proofgen.hppg","true").strip()=="false"
    run("replay",synth/"proofgen.hppg","--source",fixtures/"joint.sl")
    demo=root/"demo"
    run("compiler-demo","--target","python","--out",demo)
    assert run("run",demo/"proofgen.hppg","PGSucc(PGSucc(PGZero()))").strip()=="PGAddOne(PGAddOne(PGHalt()))"
    src=("PGSource","PGSucc",(("PGSource","PGZero",()),))
    assert runpy.run_path(str(demo/"target/program.py"))["hp_entry"](src)==("PGCode","PGAddOne",(("PGCode","PGHalt",()),))
    machine=root/"machine"
    run("compile",fixtures/"twice.hpir","--target","x86-64","--out",machine)
    run("replay",machine/"proofgen.hppg","--artifacts",machine/"target")
    binary=machine/"target/machine.bin"; assert binary.stat().st_size>0
    data=binary.read_bytes();binary.write_bytes(bytes([data[0]^1])+data[1:]);run("replay",machine/"proofgen.hppg",ok=False)
    mlvm=root/"mlvm"
    run("compile",fixtures/"twice.hpir","--target","mlvm","--out",mlvm)
    assert (mlvm/"target/program.mlvm.json").stat().st_size>0
    custom=root/"custom"
    run("extract",proof,"--target","mylang","--profile",fixtures/"custom.profile","--out",custom)
    run("replay",custom/"proofgen.hppg","--profile",fixtures/"custom.profile")
    assert run("run",custom/"proofgen.hppg","41").strip()=="42"
    parsed=root/"parsed.hpir"
    run("parse-target",fixtures/"custom.profile",custom/"target/program.hp","--out",parsed)
    assert parsed.read_bytes()==(custom/"optimized.hpir").read_bytes()
    dangling=root/"dangling.hpir"
    absent=root/"absent.hpir"
    dangling.symlink_to(absent)
    run("parse-target",fixtures/"custom.profile",custom/"target/program.hp","--out",dangling,ok=False)
    assert not absent.exists()
    prefix=root/"prefix.profile"
    prefix.write_text(run("profile-default").replace("delimiters ()","delimiters {}"))
    default_name=root/"default-profile-name"
    run("extract",proof,"--target","prefix","--profile",prefix,"--out",default_name)
    assert (default_name/"target/program.hp").read_text().startswith("{program")
    calc=root/"calculator"
    language=fixtures/"calculator.hen"
    run("language",language,"--target","python","--out",calc)
    tree="Combine(Literal(-3),-10,Literal(12))"
    assert run("run",calc/"proofgen.hppg",tree).strip()=="42"
    constructor=lambda n,fields: ("Expression",n,fields)
    args=constructor("Combine",(constructor("Literal",(-3,)),-10,constructor("Literal",(12,))))
    assert runpy.run_path(str(calc/"target/program.py"))["hp_entry"](args)==42
    front=calc/"frontend"
    run("replay",calc/"proofgen.hppg","--source",language,"--frontend",front)
    rerun=root/"calculator-copy"
    run("language",language,"--target","python","--out",rerun)
    files=lambda out: {p.relative_to(out):p.read_bytes() for p in out.rglob("*") if p.is_file()}
    assert files(calc)==files(rerun)
    grammar=front/"grammar.nt"
    grammar.write_bytes(grammar.read_bytes()+b"\n")
    run("replay",calc/"proofgen.hppg",ok=False)
    interop=root/"interop"
    run("compile",fixtures/"twice.hpir","--target","c-bv64-interop","--out",interop)
    run("replay",interop/"proofgen.hppg")
    assert (interop/"target/proofgen.xbind").is_file()
    assert (interop/"target/ProofGenBridge.am8").is_file()
print("ProofGen CLI: pipeline origins, target replay, interop products, deterministic publication and tamper rejection passed")
