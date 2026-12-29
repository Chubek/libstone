#!/usr/bin/env python3
from pathlib import Path
import subprocess, sys, tempfile
exe,root,parser=sys.argv[1],Path(sys.argv[2]),sys.argv[3]
with tempfile.TemporaryDirectory() as tmp:
    path=Path(tmp)
    source=path/"ml.hen"
    source.write_text("theory ML:HOL { theorem id:forall p:Bool,p->p proof {intro p; ml;} }")
    args=[exe,"check","--chicken","ml",str(root/"ChickenML/chickenml.py"),parser,str(root/"ChickenML/examples/tactics.sml"),"--out",str(path/"proofs"),str(source)]
    p=subprocess.run(args,capture_output=True,text=True,timeout=60)
    if p.returncode:raise AssertionError((p.stdout,p.stderr))
    p=subprocess.run([exe,"replay",str(path/"proofs/id.fst"),str(path/"proofs/id.fsp")],capture_output=True,text=True,timeout=60)
    if p.returncode:raise AssertionError((p.stdout,p.stderr))
print("ChickenML CLI proof and replay passed")
