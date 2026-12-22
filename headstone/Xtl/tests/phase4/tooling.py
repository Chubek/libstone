import hashlib
import json
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

src=Path(sys.argv[1])
xtlsh=Path(sys.argv[2])
aot=Path(sys.argv[3])
lib=Path(sys.argv[4])
cc=sys.argv[5]
ffi=sys.argv[6]=="ON"
def run(args,success=True,**kw):
    p=subprocess.run([str(x) for x in args],capture_output=True,text=True,timeout=90,**kw)
    if (p.returncode==0)!=success:
        raise AssertionError((args,p.returncode,p.stdout,p.stderr))
    return p.stdout

with tempfile.TemporaryDirectory() as temp:
    root=Path(temp)
    manifest=root/"Xtlfile.json"
    assert (src/"tools/xtlbuild").is_file()
    python=sys.executable
    spec={"default":"join","path":os.environ.get("PATH","/usr/bin:/bin"),"tasks":{
      "a":{"argv":[python,"-c","from pathlib import Path; Path('a').write_text('A')"],"outputs":["a"]},
      "b":{"argv":[python,"-c","from pathlib import Path; Path('b').write_text('B')"],"outputs":["b"]},
      "join":{"deps":["a","b"],"inputs":["a","b"],"outputs":["out"],
        "argv":[python,"-c","from pathlib import Path; Path('out').write_text(Path('a').read_text()+Path('b').read_text())"]}
    }}
    manifest.write_text(json.dumps(spec))
    args=[python,src/"tools/xtlbuild","-f",manifest,"-j","2","--allow-host"]
    assert run(args).count("built")==3
    assert (root/"out").read_text()=="AB"
    assert run(args).count("cached")==3
    # Failed or cyclic tasks cannot publish undeclared artifacts.
    spec["tasks"]["join"]["deps"]=["a"]
    manifest.write_text(json.dumps(spec))
    run(args,success=False)
    spec["tasks"]["join"]["deps"]=["a","b"]
    spec["tasks"]["a"]["deps"]=["join"]
    manifest.write_text(json.dumps(spec));run(args,success=False)
    # Pinned repository content and path traversal rejection.
    zip_path=root/"pkg.zip"
    with zipfile.ZipFile(zip_path,"w") as z:
        z.writestr("pkgIndex.tcl","package ifneeded Example 1.0 [list source [file join $dir example.tcl]]")
        z.writestr("example.tcl","package provide Example 1.0")
    index=root/"index.json";store=root/"store";lock=root/"lock.json"
    def index_for(file):
        index.write_text(json.dumps({"packages":{"Example":{"1.0":{"url":file.name,"sha256":hashlib.sha256(file.read_bytes()).hexdigest()}}}}))
    index_for(zip_path)
    repo=[python,src/"tools/xtlrepo",index.as_uri(),"Example","1.0","--allow-file","--store",store,"--lock",lock]
    run(repo);assert (store/"Example-1.0/example.tcl").exists() and lock.exists()
    run(repo,success=False)
    bad=root/"bad.zip"
    with zipfile.ZipFile(bad,"w") as z:z.writestr("../escaped","bad")
    index_for(bad)
    run([python,src/"tools/xtlrepo",index.as_uri(),"Example","1.0","--allow-file","--store",root/"badstore"],success=False)
    assert not (root/"escaped").exists()
    # Real script AOT: generate C for command nodes, compile, execute, compare.
    script=root/"script.tcl";script.write_text('proc f {x} {expr {$x*2}}\nset a 21\nputs [f $a]\nputs [list {*}{one two} "a b"]\n')
    c=root/"prog.c";exe=root/"prog"
    run([aot,"--script",script,"-o",c])
    assert "Xtl_RunPreparedCommand" in c.read_text() and "Xtl_EvalEx" not in c.read_text()
    run([cc,"-std=c17","-Wall","-Wextra","-Werror","-I"+str(src/"include"),c,lib,"-ldl","-lpthread","-lm","-lstdc++","-o",exe])
    assert run([exe])==run([xtlsh,script])
    # Compiler-generated Millstone checksum wrapper; actual dynamic load in FFI builds.
    if ffi and shutil.which("gcc"):
        bindings=root/"bindings"
        run([python,src/"tools/xtl-kbind","--kernels",src/"../../millstone/kernels","--xtl-include",src/"include","--out",bindings,"--cc","gcc","--byte-pairs","--build","mulib-adler32.h"])
        records=json.loads((bindings/"bindings.json").read_text())
        assert len(records[0]["bound"])==2 and records[0]["status"]=="built"
        script.write_text('load [lindex $argv 0] Millstone_adler32_Init\nputs [::millstone::adler32::mulib_adler32 abc]\n')
        assert run([xtlsh,script,bindings/"adler32/binding.so"]).strip()=="38600999"
print("phase4 tooling passed")
