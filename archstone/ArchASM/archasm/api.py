"""Public in-process ArchASM SDK."""
from __future__ import annotations
from pathlib import Path
import os,json
from archml import api as am
from archbe.irgen.target_ir import TargetIR
from .assembler import Assembler,AssemblyResult
from .profiles import DirectiveRegistry,SyntaxProfile
from .native import Native,Error
from .highlevel import lower_with_origins

BASE=Path(__file__).resolve().parents[1]
def specs(root=None):
    if root is None:
        root=os.environ.get("ARCHASM_STDSPEC") or BASE.parents[1]/"archstone"/"ArchML"/"stdspec"
        if not Path(root).is_dir():root=BASE/"stdspec"
    return am.standard_spec_entry_points(root)
def target(spec,*,parameters=None,features=None,root=None):
    path=Path(spec)
    if path.is_file():
        if path.suffix==".archdb":
            if parameters or features:raise Error("cannot override compiled ArchDB parameters/features")
            return am.load_database(path)
        return am.compile_file(path,parameters=parameters,features=features)
    options=[]
    query=str(spec).casefold()
    for p in specs(root):
        parsed=am.parse_source(p.read_text(),str(p))
        name=parsed["name"]
        if query in (name.casefold(),p.parent.name.casefold() if p.name=="root.arch" else p.stem.casefold()):
            options.append(p)
    if len(options)!=1:raise Error("unknown or ambiguous architecture: "+str(spec))
    return am.compile_file(options[0],parameters=parameters,features=features)
def syntax_source(spec):
    path=Path(spec)
    if not path.is_file():path=BASE/"syntax"/(str(spec)+".asmsyn")
    if not path.is_file():raise Error("syntax profile not found")
    return path.read_text(encoding="utf-8")
def assembler(spec,*,native=None,directive_sources=(),syntax=None,scripts=None,formats=None,
              neotmg=None,parameters=None,features=None,root=None):
    db=spec if isinstance(spec,dict) else target(spec,parameters=parameters,features=features,root=root)
    registry=DirectiveRegistry(neotmg)
    for source in directive_sources:registry.load(source)
    return Assembler(db,native=native,registry=registry,syntax=syntax_source(syntax) if syntax else None,
                     scripts=scripts,formats=formats,neotmg=neotmg)
def assemble_highlevel(engine,source,*,name="<hasm>",parser=None,defines=None,include_root=None,**options):
    if not isinstance(source,str) or len(source.encode())>1<<20 or "\0" in source:raise Error("HASM source size/NUL limit")
    rendered=engine.native.preprocess(source,name,defines or {},include_root)
    rendered_name=name if rendered==source else name+":rendered"
    lowered,origins=lower_with_origins(rendered,parser,engine.db["address_width"],rendered_name,debug=options.get("debug",False))
    return engine._assemble(lowered,name+":lowered",origins=origins,debug_name=rendered_name,**options)
def disassemble(db,data,*,structured=False):
    ir=TargetIR(db);program=ir.lift(data)
    if structured:return "\n".join(".op "+r["op"]+" "+json.dumps(r["operands"],sort_keys=True,separators=(",",":")) for r in program["records"])+"\n"
    return ir.render(program)
def compile_request(target_name,source,options_json):
    """JSON-compatible entry point for the native embedding adapter."""
    options=json.loads(options_json)
    if not isinstance(options,dict):raise Error("options must be a JSON object")
    engine_options={}
    for key in ("syntax","scripts","formats","neotmg","parameters","features","root"):
        if key in options:engine_options[key]=options.pop(key)
    high=options.pop("highlevel",False)
    native=Native(options.pop("native_library",None))
    engine=assembler(target_name,native=native,**engine_options)
    result=assemble_highlevel(engine,source,**options) if high else engine.assemble(source,**options)
    return result.artifact,json.dumps(result.manifest(),sort_keys=True)

__all__=["Assembler","AssemblyResult","DirectiveRegistry","SyntaxProfile","Native","Error",
         "specs","target","syntax_source","assembler","assemble_highlevel","disassemble","compile_request"]
