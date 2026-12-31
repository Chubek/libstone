import ctypes
import struct
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"python"))
from archlld import Engine, Options, PrepareOptions, Error

cli, lib, formats = sys.argv[1:]
def run(*a, **kw):
    return sp.run([cli,"--formats",formats,*map(str,a)],check=True,text=True,capture_output=True,**kw)

def pe64_fixture():
    b=bytearray(0x600)
    def put(off,width,value):
        b[off:off+width]=value.to_bytes(width,"little")
    put(0,2,0x5a4d);put(60,4,0x80);put(0x80,4,0x4550);put(0x84,2,0x8664);put(0x86,2,1);put(0x94,2,240)
    o=0x98;put(o,2,523);put(o+16,4,0x1000);put(o+24,8,0x140000000);put(o+60,4,0x200);put(o+108,4,16)
    d=o+112;put(d+8,4,0x1020);put(d+12,4,40);put(d+40,4,0x1140);put(d+44,4,12)
    s=o+240;b[s:s+2]=b".d";put(s+8,4,0x500);put(s+12,4,0x1000);put(s+16,4,0x400);put(s+20,4,0x200);put(s+36,4,0x40000000)
    put(0x220,4,0x10a0);put(0x22c,4,0x1080);put(0x230,4,0x10d0);b[0x280:0x285]=b"A.dll"
    put(0x2a0,8,0x1100);put(0x2a8,8,(1<<63)|17);b[0x302:0x305]=b"Foo";put(0x340,4,0x1000);put(0x344,4,12);put(0x348,2,(10<<12)|0x180);put(0x380,8,0x140001000)
    return bytes(b)

with tempfile.TemporaryDirectory() as tmp:
    t=Path(tmp)
    (t/"a.s").write_text(".globl _start\n.text\n_start: call helper\nmov %eax,%edi\nmov $60,%eax\nsyscall\n")
    (t/"b.s").write_text(".globl helper\n.text\nhelper: mov $42,%eax\nret\n")
    for f in ["a","b"]:
        sp.run(["as","--64","-o",t/(f+".o"),t/(f+".s")],check=True)
    inputs=[t/"a.o",t/"b.o"]
    image=t/"image"
    report=json.loads(run("link","-o",image,"--proof",t/"proof","--dot",t/"graph.dot","--gbin",t/"graph.gbin",*inputs).stdout)
    assert report["proof_count"]>=3
    assert (t/"graph.gbin").read_bytes()[:4]==b"GBIN"
    assert sp.run([image]).returncode==42
    run("verify",image,t/"proof")
    tampered=bytearray(image.read_bytes())
    # Find actual encoded relocation from the report and damage its file byte.
    rel=report["relocations"][0]
    sec=next(s for s in report["sections"] if s["module"]==rel["module"] and s["index"]==rel["section"])
    tampered[sec["offset"]+rel["offset"]]^=1
    (t/"tampered").write_bytes(tampered)
    bad=sp.run([cli,"--formats",formats,"verify",t/"tampered",t/"proof"],capture_output=True)
    assert bad.returncode!=0
    assert json.loads(run("virtual-load",image).stdout)["initialized"] is False
    (t/"script.ld").write_text("ENTRY(_start) SECTIONS { .text : { *(.text) } }")
    run("link","-o",t/"ldimage","--script","ld",t/"script.ld",*inputs)
    assert sp.run([t/"ldimage"]).returncode==42
    with Engine(formats,lib) as engine:
        if engine.lib.archlld_native_available():
            merged=engine.native_link(inputs,mode="partial")
            assert merged.report["image"]["metadata"]["type"]==1
            (t/"shared.s").write_text(".globl answer\n.type answer,@function\n.text\nanswer: mov $42,%eax\nret\n")
            sp.run(["as","--64","-o",t/"shared.o",t/"shared.s"],check=True)
            shared=engine.native_link([t/"shared.o"],mode="shared")
            (t/"libanswer.so").write_bytes(shared.image)
            with engine.system_library(t/"libanswer.so") as sl:
                answer=ctypes.CFUNCTYPE(ctypes.c_int)(sl.symbol("answer"))
                assert answer()==42
            run("native-link","--mode","shared","--structural","-o",t/"libsecond.so",t/"shared.o")
        result=engine.link(inputs)
        assert result.image==image.read_bytes()
        def compiler_callback(objects,facts):
            assert any(symbol["name"]=="helper" for symbol in facts["symbols"])
            return objects
        assert engine.transform_link(inputs,compiler_callback).image==result.image
        engine.verify(("image", result.image),result.proofs)
        assert engine.inspect(inputs[0]).report["format"]=="elf64le"
        assert engine.virtual_load(("image", result.image)).report["regions"]
        with engine.session(t/"db") as db:
            first=db.link("main",inputs)
            second=db.link("main",inputs)
            assert not first.report["cache_hit"] and second.report["cache_hit"]
            rev=first.report["revision"]
            db.fork("alternate",rev)
            assert db.link("alternate",inputs).report["cache_hit"]
            changed=db.link("main",inputs,Options(base=0x500000))
            assert not changed.report["cache_hit"] and changed.report["reused_input_analyses"]==2
            assert changed.image!=first.image
            assert "policy" in db.compare(rev,changed.report["revision"])["inputs"]
            db.restore("main",changed.report["revision"],rev)
            assert db.link("main",inputs).report["cache_hit"]
            assert len(db.history("main"))==3
        with engine.prepare(("linked",result.image)) as prepared:
            assert prepared.info["proof_checked"] and prepared.info["layout_proofs"]>=2
            prepared.verify()
            with engine.address_space() as namespace:
                with namespace.plan_prepared(prepared) as plan:namespace.commit(plan)
                with namespace.lease("linked") as lease:
                    assert lease.read(prepared.info["entry"],1)
                namespace.unload("linked")
        with engine.address_space() as space:
            base=0x150000000
            guest=("guest",pe64_fixture())
            symbols={("A.dll","Foo"):0x12345000,("A.dll","#17"):0x12346000}
            with engine.prepare(guest,PrepareOptions("pe64",base),lambda m,s:symbols.get((m,s))) as prepared:
                assert prepared.info["proof_checked"] and prepared.info["fixups"]==3
                assert all(prepared.fixup(i)["certificate"] for i in range(3))
                prepared.verify()
            with space.prepare_pe(guest,base,lambda m,s:symbols.get((m,s)),format="pe64") as plan:
                space.commit(plan)
                assert space.version==1
                try:
                    space.commit(plan)
                    raise AssertionError("stale plan accepted")
                except Error:
                    pass
            with space.lease("guest") as mapped:
                assert int.from_bytes(mapped.read(base+0x1180,8),"little")==base+0x1000
                assert int.from_bytes(mapped.read(base+0x10d0,8),"little")==0x12345000
                assert int.from_bytes(mapped.read(base+0x10d8,8),"little")==0x12346000
                try:
                    space.unload("guest")
                    raise AssertionError("active lease was unloaded")
                except Error:
                    pass
            space.unload("guest")
            assert space.version==2
        if engine.capabilities & (1<<4):
            (t/"debug.c").write_text('#line 77 "fixture.c"\nvoid _start(void) { for (;;) {} }\n')
            sp.run(["cc","-g","-gdwarf-5","-O0","-ffreestanding","-fno-pic","-fno-asynchronous-unwind-tables","-Wa,--compress-debug-sections=none","-c","-o",t/"debug.o",t/"debug.c"],check=True)
            debug_image=engine.link([t/"debug.o"])
            line=engine.debug(("debug",debug_image.image),debug_image.report["entry"])
            assert line["line"]==77 and line["file"].endswith("fixture.c")
            run("link","--strip-debug","-o",t/"stripped",t/"debug.o")
            assert engine.debug(t/"stripped")["lines"]==[]
        ipc_exe=Path(cli).with_name("archlld-ipc")
        if engine.capabilities & (1<<5) and ipc_exe.exists():
            client,server=engine.ipc_pair()
            try:
                rd,wr=server.descriptors
                process=sp.Popen([ipc_exe,"serve","--formats",formats,"--read-fd",str(rd),"--write-fd",str(wr),"--session-store",str(t/"ipcdb")],pass_fds=(rd,wr))
                server.close()
                assert client.request("ping").report["protocol"]==1
                assert client.request("link",inputs).image==result.image
                ipc_first=client.session_request("link","ipcmain",inputs)
                ipc_cache=client.session_request("link","ipcmain",inputs)
                assert ipc_first.image==result.image and ipc_cache.report["cache_hit"]
                assert client.session_request("history","ipcmain").report
                client.close()
                assert process.wait(timeout=10)==0
            finally:
                server.close();client.close()
        llx="(policies (rule (section .text ?module ?size ?flags) (align .text 32)))"
        p=engine.link(inputs,script=("llx",llx))
        assert all(x["address"]%32==0 for x in p.report["sections"] if x["name"]==".text")
        script="return extens1bl('archlld.propose','align','.text','32')"
        try:
            scr=engine.link(inputs,script=("ccamr",script))
            assert all(s["address"] % 32 == 0 for s in scr.report["sections"] if s["name"]==".text")
        except Error as e:
            if "without Extens1bl" not in str(e) and "interpreter unavailable" not in str(e):
                raise
        for path in ["/lib/x86_64-linux-gnu/libc.so.6","/usr/lib/libc.so.6"]:
            if Path(path).exists():
                with engine.system_library(path) as system:
                    strlen=ctypes.CFUNCTYPE(ctypes.c_size_t,ctypes.c_char_p)(system.symbol("strlen"))
                    assert strlen(b"archlld")==7
                break
print("native executable, proof replay/tamper rejection, graph, virtual and system loading, Python, session and LD script integration passed")
