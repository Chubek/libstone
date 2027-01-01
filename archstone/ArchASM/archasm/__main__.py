from __future__ import annotations
import argparse
import json
import os
from pathlib import Path
import sys
import tempfile
from archml import api as am
from . import api
from .native import Error,Native
from .profiles import DirectiveRegistry,SyntaxProfile
from .expressions import integer

def read(path,maximum=1<<20):
    if path=="-":
        b=sys.stdin.buffer.read(maximum+1)
    else:
        with open(path,"rb") as f:b=f.read(maximum+1)
    if len(b)>maximum:raise Error("input size limit")
    return b
def atomic(path,data,protect=()):
    if path=="-":
        sys.stdout.buffer.write(data);return
    p=Path(path)
    for x in protect:
        if x=="-" or x is None:continue
        q=Path(x)
        if p.resolve()==q.resolve() or p.exists() and q.exists() and os.path.samefile(p,q):raise Error("output would overwrite input")
    tmp=None
    try:
        with tempfile.NamedTemporaryFile(dir=p.parent,prefix=".archasm-",delete=False) as f:
            tmp=Path(f.name);f.write(data);f.flush();os.fsync(f.fileno())
        os.replace(tmp,p);tmp=None
    finally:
        if tmp:tmp.unlink(missing_ok=True)
def definitions(rows):
    out={}
    for row in rows:
        k,sep,v=row.partition("=")
        if not sep or not k or k in out:raise Error("invalid/duplicate definition")
        try:value=json.loads(v)
        except ValueError:value=v
        if type(value) not in (str,int,bool):raise Error("define requires string, integer or Boolean")
        out[k]=value
    return out
def listing_line(row):
    origin=row.get("origin")
    location=f"{origin['file']}:{origin['line']}:{origin['column']}" if origin else f"{row['file']}:{row['line']}"
    return f"{row['section']}+{row['offset']:08x}  {row['bytes']:<24} {location}  {row['source']}"
def common(p):
    p.add_argument("--target","-t",required=True)
    p.add_argument("--stdspec")
    p.add_argument("--parameter",action="append",default=[])
    p.add_argument("--feature",action="append",default=[])
def selected(args):
    pars=definitions(args.parameter);features={}
    for value in args.feature:
        k,sep,v=value.partition("=")
        if not sep or v not in ("on","off") or k in features:raise Error("feature requires NAME=on|off")
        features[k]=v=="on"
    return api.target(args.target,root=args.stdspec,parameters=pars or None,features=features or None)
def main(argv=None):
    p=argparse.ArgumentParser(prog="archasm",description="ArchML-driven assembler and object emitter")
    p.add_argument("--version",action="version",version="ArchASM 0.1.0")
    sub=p.add_subparsers(dest="command",required=True)
    targets=sub.add_parser("targets");targets.add_argument("--stdspec")
    desc=sub.add_parser("describe");common(desc)
    asm=sub.add_parser("assemble",aliases=["asm"]);common(asm)
    asm.add_argument("source");asm.add_argument("-o","--output",required=True)
    asm.add_argument("-f","--format",choices=("bin","elf","coff","macho","tir","text","spirv"),default="bin")
    asm.add_argument("--syntax");asm.add_argument("--directives",action="append",default=[])
    asm.add_argument("-D","--define",action="append",default=[]);asm.add_argument("--include-root");asm.add_argument("--no-qmr",action="store_true")
    asm.add_argument("--scripts",action="store_true");asm.add_argument("--script-library")
    asm.add_argument("--native-library");asm.add_argument("--formats");asm.add_argument("--neotmg")
    asm.add_argument("--base",type=lambda s:integer(s),default=0);asm.add_argument("--machine",type=lambda s:integer(s));asm.add_argument("--elf-flags",type=lambda s:integer(s))
    asm.add_argument("--spirv-bound",type=int);asm.add_argument("--spirv-version",choices=tuple(f"1.{n}" for n in range(7)));asm.add_argument("-g","--debug",action="store_true")
    asm.add_argument("--high-level",action="store_true");asm.add_argument("--hasm-parser")
    asm.add_argument("--manifest");asm.add_argument("--listing");asm.add_argument("--expanded")
    dis=sub.add_parser("disassemble",aliases=["dis"]);common(dis);dis.add_argument("source");dis.add_argument("-o","--output",default="-");dis.add_argument("--structured",action="store_true")
    chk=sub.add_parser("check-directives");chk.add_argument("source");chk.add_argument("--neotmg")
    syn=sub.add_parser("check-syntax");common(syn);syn.add_argument("source");syn.add_argument("--native-library");syn.add_argument("--neotmg")
    verify=sub.add_parser("verify-object");verify.add_argument("descriptor");verify.add_argument("object");verify.add_argument("--native-library")
    args=p.parse_args(argv)
    try:
        if args.command=="targets":
            for spec in api.specs(args.stdspec):
                db=am.compile_file(spec);model,ops=am.instruction_descriptors(db)
                print(f"{db['architecture']}\t{model['container']}\t{len(ops)}\t{spec}")
        elif args.command=="describe":
            from archbe.irgen.target_ir import TargetIR
            print(json.dumps(TargetIR(selected(args)).descriptor(),indent=2,sort_keys=True))
        elif args.command in ("assemble","asm"):
            script=args.script_library
            if args.scripts:
                script=script or os.environ.get("ARCHASM_EXTENS1BL_LIBRARY")
                if not script:raise Error("script support unavailable; specify --script-library")
            elif script:raise Error("--script-library requires --scripts")
            db=selected(args)
            engine=api.assembler(db,native=Native(args.native_library),directive_sources=[read(x,262144).decode() for x in args.directives],
                syntax=args.syntax,scripts=script,formats=args.formats,neotmg=args.neotmg)
            options=dict(format=args.format,base=args.base,machine=args.machine,elf_flags=args.elf_flags,
                         spirv_bound=args.spirv_bound,spirv_version=args.spirv_version,debug=args.debug)
            source=read(args.source).decode("utf-8")
            if args.high_level:
                if args.no_qmr:raise Error("HASM always uses QMR preprocessing")
                result=api.assemble_highlevel(engine,source,name=args.source,parser=args.hasm_parser,
                    defines=definitions(args.define),include_root=args.include_root,**options)
            else:
                result=engine.assemble(source,name=args.source,defines=definitions(args.define),include_root=args.include_root,
                    preprocess=not args.no_qmr,**options)
            outputs=[(args.output,result.artifact)]
            if args.manifest:outputs.append((args.manifest,(json.dumps(result.manifest(),indent=2,sort_keys=True)+"\n").encode()))
            if args.listing:outputs.append((args.listing,("\n".join(map(listing_line,result.listing))+"\n").encode()))
            if args.expanded:outputs.append((args.expanded,("\n".join(x.text for x in result.expanded)+"\n").encode()))
            protected=[args.source,args.target,args.syntax,*args.directives]
            if len({str(Path(x).resolve()) if x!="-" else "-" for x,_ in outputs})!=len(outputs):raise Error("duplicate output path")
            # Validate destinations before publishing any result.
            for path,_ in outputs:
                if path=="-":continue
                for other in protected:
                    if other and other!="-" and (Path(path).resolve()==Path(other).resolve() or Path(path).exists() and Path(other).exists() and os.path.samefile(path,other)):
                        raise Error("output would overwrite input")
                if not Path(path).parent.is_dir():raise Error("output parent absent")
            for path,data in outputs:atomic(path,data,protected)
        elif args.command in ("disassemble","dis"):
            data=api.disassemble(selected(args),read(args.source,16<<20),structured=args.structured)
            atomic(args.output,data.encode(),[args.source,args.target])
        elif args.command=="check-directives":
            reg=DirectiveRegistry(args.neotmg,standard=False);reg.load(read(args.source,262144).decode())
            print(f"{len(reg.directives)} directive declarations accepted")
        elif args.command=="check-syntax":
            profile=SyntaxProfile(read(args.source,262144).decode(),selected(args),Native(args.native_library),args.neotmg)
            print(f"{profile.name}: {len(profile.forms)} conflict-free LibLR forms")
        elif args.command=="verify-object":
            Native(args.native_library).verify(args.descriptor,read(args.object,16<<20));print("ArchBFO verified object")
        return 0
    except (Error,am.ArchMLError,OSError,ValueError,TypeError) as exc:
        print(f"archasm: {exc}",file=sys.stderr);return 1
if __name__=="__main__":raise SystemExit(main())
