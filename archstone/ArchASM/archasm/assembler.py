"""Specification-driven assembly with checked layout, references and artifacts."""
from __future__ import annotations
from dataclasses import dataclass,field
import hashlib
import json
import re
from pathlib import Path
from string import Formatter
import os

from archml import api as am
from archbe.irgen.target_ir import TargetIR
from .native import Native,Error
from .profiles import DirectiveRegistry,SyntaxProfile,_json
from .expressions import Affine,expression,integer,IDENT,split_args,literal_string
from .expand import Expander,parse_directive,SourceLine
from .scripts import Scripts
from .debug import DebugSection,Fixup,compile_unit,scalar_type

MAX=16<<20
BASE=Path(__file__).resolve().parents[1]
LABEL=re.compile(r"([A-Za-z_.$][A-Za-z0-9_.$]*):\s*")
# Reviewed format identities, not an instruction catalogue. Custom targets
# can emit raw/TIR or explicitly supply their ELF identity.
ELF={
    ("AMD64",64,"little"):(62,0),
    ("AArch64",64,"little"):(183,0),
    ("RISCV32",32,"little"):(243,0),
    ("RISCV64",64,"little"):(243,0),
    ("RISCV64IM",64,"little"):(243,0),
    ("MIPS32",32,"little"):(8,0x50001000),
}
def align(n,a):
    if type(a) is not int or a<=0 or a>1048576 or a&(a-1):raise Error("alignment must be a power of two <= 1 MiB")
    v=(n+a-1)&-a
    if v>MAX:raise Error("layout size limit")
    return v
def check_name(name):
    if not isinstance(name,str) or not IDENT.fullmatch(name) or len(name)>256 or name==".":raise Error(f"invalid symbol/section name {name!r}")
    return name

@dataclass
class Section:
    name:str
    flags:int
    alignment:int
    nobits:bool=False
    size:int=0
    data:bytes=b""
    base:int=0
@dataclass
class Symbol:
    name:str
    section:str|None=None
    value:int=0
    size:int=0
    binding:int=0
    type:int=0
    visibility:int=0
    defined:bool=False
    external:bool=False
    size_expr:tuple|None=None
@dataclass(frozen=True)
class Relocation:
    section:str;symbol:str;type:int;width:int;offset:int;addend:int
@dataclass(frozen=True)
class Item:
    section:str;offset:int;size:int;kind:str;payload:object;origin:SourceLine
@dataclass(frozen=True)
class Struct:
    name:str;size:int;alignment:int;fields:dict
@dataclass
class AssemblyResult:
    architecture:str
    fingerprint:str
    format:str
    artifact:bytes
    sections:tuple
    symbols:tuple
    relocations:tuple
    records:tuple
    listing:tuple
    expanded:tuple
    structures:dict
    def manifest(self):
        return {"schema":"archasm/1","architecture":self.architecture,"target_sha256":self.fingerprint,
            "format":self.format,"artifact_sha256":hashlib.sha256(self.artifact).hexdigest(),
            "sections":[{"name":s.name,"size":s.size,"alignment":s.alignment,"flags":s.flags,"nobits":s.nobits,"base":s.base,"sha256":hashlib.sha256(s.data).hexdigest()} for s in self.sections],
            "symbols":[{"name":s.name,"section":s.section,"value":s.value,"size":s.size,"binding":s.binding,"type":s.type,"visibility":s.visibility,"defined":s.defined} for s in self.symbols],
            "relocations":[vars(r) for r in self.relocations],"listing":list(self.listing),
            "structures":{k:{"size":v.size,"alignment":v.alignment,"fields":v.fields} for k,v in self.structures.items()}}

class Assembler:
    def __init__(self,db,*,native=None,registry=None,syntax=None,scripts=None,formats=None,neotmg=None):
        self.target=TargetIR(db);self.db=self.target.db
        self.native=native or Native()
        self.registry=registry or DirectiveRegistry(neotmg)
        self.syntax=SyntaxProfile(syntax,self.db,self.native,neotmg) if isinstance(syntax,str) else syntax
        self.scripts=Scripts(scripts) if scripts else None
        self.formats=Path(formats or os.environ.get("ARCHASM_BFO_FORMATS") or BASE.parents[1]/"archstone"/"ArchBFO"/"formats")
    def assemble(self,source,*,name="<assembly>",format="bin",base=0,defines=None,include_root=None,
                  preprocess=True,machine=None,elf_flags=None,spirv_bound=None,spirv_version=None,debug=False):
        if not isinstance(source,str) or len(source.encode())>1<<20 or "\0" in source:raise Error("source size/NUL limit")
        if preprocess:source=self.native.preprocess(source,name,defines or {},include_root)
        return self._assemble(source,name,format=format,base=base,machine=machine,elf_flags=elf_flags,
                              spirv_bound=spirv_bound,spirv_version=spirv_version,debug=debug)
    def _assemble(self,source,name,*,format="bin",base=0,machine=None,elf_flags=None,
                  spirv_bound=None,spirv_version=None,debug=False,origins=None,debug_name=None):
        if len(source.encode())>4*1024*1024 or "\0" in source:raise Error("preprocessed source limit")
        lines=Expander(self.registry,self.db,self.scripts).expand(source,name,origins)
        return _Assembly(self,format,base,machine,elf_flags,spirv_bound,spirv_version,debug).run(lines,debug_name or name)

class DirectiveContext:
    """Trusted SDK action surface. The action still goes through layout checks."""
    def __init__(self,owner,origin):self._owner=owner;self._origin=origin
    def call(self,action,*args):self._owner.action(action,list(args),self._origin,custom=False)
    @property
    def offset(self):return self._owner.current.size
    @property
    def section(self):return self._owner.current.name

class _Assembly:
    def __init__(self,owner,fmt,base,machine,flags,bound,version,debug):
        if fmt not in {"bin","elf","tir","text","spirv","coff","macho"}:raise Error("unsupported output format")
        if type(base) is not int or not 0<=base<1<<64:raise Error("invalid base address")
        if fmt in {"elf","coff","macho"} and base:raise Error("relocatable object requires base zero")
        self.a=owner;self.target=owner.target;self.db=owner.db
        self.format=fmt;self.base=base;self.bits=self.db["address_width"];self.endian=self.db["endian"]
        self.object=fmt in {"elf","coff","macho"}
        self.sections={};self.symbols={};self.constants={};self.structures={}
        self.items=[];self.records=[];self.relocs=[];self.listing=[]
        self.current=self.select(".text","ax",16,"progbits")
        self.bound=bound;self.spirv_version=version;self.debug=debug;self.debug_file=None;self.debug_line=None;self.debug_rows=[]
        self.debug_types={}
        self.machine=machine;self.flags=flags
        self.descriptor=None
        if fmt=="elf":
            identity=ELF.get((self.db["architecture"],self.bits,self.endian))
            if machine is None:
                if identity is None:raise Error("no reviewed ELF identity for target; choose raw/TIR or specify machine")
                self.machine=identity[0]
            self.flags=(identity[1] if identity else 0) if flags is None else flags
            if self.bits not in (32,64) or type(self.machine) is not int or not 0<self.machine<=65535 or type(self.flags) is not int or not 0<=self.flags<1<<32:
                raise Error("unsupported ELF target identity")
            self.descriptor=self.a.formats/f"elf{self.bits}{'le' if self.endian=='little' else 'be'}.abfo"
        elif fmt in {"coff","macho"}:
            mapping={"AMD64":(0x8664,0x01000007),"AArch64":(0xaa64,0x0100000c)}
            if self.db["architecture"] not in mapping or self.bits!=64 or self.endian!="little":
                raise Error("COFF/Mach-O provider requires reviewed AMD64/AArch64 identity")
            expected=mapping[self.db["architecture"]][0 if fmt=="coff" else 1]
            if machine not in (None,expected) or flags not in (None,0):raise Error("object identity mismatch")
            self.machine=expected;self.flags=0
            self.descriptor=self.a.formats/("coff64.abfo" if fmt=="coff" else "macho64le.abfo")
            if debug:raise Error("DWARF line emission currently requires ELF")
    def select(self,name,flags=None,alignment=None,kind=None):
        name=check_name(name)
        if name in self.sections:
            s=self.sections[name]
            if flags is not None and self.flagbits(flags)!=s.flags or kind is not None and (kind=="nobits")!=s.nobits:raise Error("conflicting section declaration")
            if alignment is not None:
                a=integer(alignment);align(0,a);s.alignment=max(s.alignment,a)
            return s
        if len(self.sections)>=4096:raise Error("section count limit")
        if flags is None:flags="a"
        if alignment is None:alignment=1
        a=integer(alignment);align(0,a)
        if kind not in (None,"progbits","nobits"):raise Error("invalid section kind")
        s=Section(name,self.flagbits(flags),a,kind=="nobits")
        self.sections[name]=s;return s
    def flagbits(self,flags):
        if not isinstance(flags,str):raise Error("invalid section flags")
        if flags.startswith('"'):flags=literal_string(flags)
        if any(c not in "awxT" for c in flags) or len(set(flags))!=len(flags):raise Error("invalid section flags")
        return (1 if "w" in flags else 0)|(2 if "a" in flags else 0)|(4 if "x" in flags else 0)|(0x400 if "T" in flags else 0)
    def symbol(self,name):
        name=check_name(name)
        if name in self.constants:raise Error(f"{name} already defined as a constant")
        if name not in self.symbols:
            if len(self.symbols)>=100000:raise Error("symbol limit")
            self.symbols[name]=Symbol(name)
        return self.symbols[name]
    def label(self,name):
        s=self.symbol(name)
        if s.defined or s.external:raise Error(f"duplicate/external definition {name}")
        s.section=self.current.name;s.value=self.current.size;s.defined=True
    def _lookup(self,name,section,off,active):
        if name==".":
            return Affine(off,((f"@section:{section}",1),))
        if name in self.constants:
            if name in active or len(active)>64:raise Error("cyclic constant definition")
            text,sec,pos=self.constants[name]
            return expression(text,lambda n:self._lookup(n,sec,pos,active|{name}))
        return Affine.symbol(name)
    def affine(self,text,section=None,off=None):
        if section is None:section=self.current.name
        if off is None:off=self.current.size
        return expression(text,lambda n:self._lookup(n,section,off,set()))
    def simplify(self,value,raw=False):
        # Section bases are independent in relocatable objects; only differences
        # inside the same section cancel before linking.
        const=value.value;terms={}
        for name,coef in value.terms:
            if name.startswith("@section:"):
                sec=name[9:];val=0
            else:
                s=self.symbols.get(name)
                if s and s.defined:
                    sec=s.section;val=s.value
                else:
                    if raw:raise Error(f"undefined symbol {name}")
                    terms[name]=terms.get(name,0)+coef;continue
            const+=val*coef
            if sec=="ABS":continue
            if raw:const+=self.sections[sec].base*coef
            else:
                key="@section:"+sec;terms[key]=terms.get(key,0)+coef
        return Affine(const,tuple(sorted((k,v) for k,v in terms.items() if v)))
    def absolute(self,text,section=None,off=None):
        return self.simplify(self.affine(text,section,off)).absolute()
    def reserve(self,kind,payload,size,ln):
        if type(size) is not int or size<0 or size>MAX or self.current.size+size>MAX or len(self.items)>=100000:raise Error("assembly layout limit")
        if self.debug and kind in ("instruction","record") and size and self.current.flags&4:
            origin=ln.position
            line,col=self.debug_line or ((origin.line,origin.column) if origin else (ln.line,0))
            file=self.debug_file or (origin.file if origin else ln.file)
            self.debug_rows.append((self.current.name,self.current.size,line,col,file))
        self.items.append(Item(self.current.name,self.current.size,size,kind,payload,ln));self.current.size+=size
    def zero(self,count,ln,fill=0):
        if not 0<=fill<=255 or self.current.nobits and fill:raise Error("invalid padding byte")
        self.reserve("fill",fill,count,ln)
    def action(self,action,args,ln,custom=True):
        if action=="select_section":
            self.current=self.select(*args)
        elif action=="emit_data":
            width,*values=args
            if width not in (1,2,4,8) or self.current.nobits:raise Error("initialized data in NOBITS or invalid width")
            for v in values:self.reserve("data",(width,v),width,ln)
        elif action=="emit_string":
            if self.current.nobits:raise Error("initialized data in NOBITS")
            terminated,*values=args
            for v in values:
                raw=literal_string(v).encode()+ (b"\0" if terminated else b"")
                self.reserve("bytes",raw,len(raw),ln)
        elif action=="reserve_zero":self.zero(self.absolute(args[0]),ln)
        elif action in {"align","power_align","seek"}:
            n=self.absolute(args[0]);fill=self.absolute(args[1]) if len(args)>1 else 0
            if action=="power_align":
                if not 0<=n<=20:raise Error("p2align exponent limit")
                n=1<<n
            if action=="seek":
                if n<self.current.size:raise Error(".org cannot move backwards")
                self.zero(n-self.current.size,ln,fill)
            else:
                end=align(self.current.size,n);self.current.alignment=max(self.current.alignment,n)
                self.zero(end-self.current.size,ln,fill)
        elif action=="binding":
            kind,*names=args;bindings={"local":0,"global":1,"weak":2}
            for name in names:self.symbol(name).binding=bindings[kind]
        elif action=="declare_external":
            for name in args:
                s=self.symbol(name)
                if s.defined:raise Error("external symbol already defined")
                s.external=True
                if s.binding==0:s.binding=1
        elif action=="visibility":
            for name in args[1:]:self.symbol(name).visibility=2
        elif action=="symbol_type":
            name,t=args;t=t.lstrip("@%")
            types={"notype":0,"object":1,"function":2,"tls_object":6}
            if t not in types:raise Error("unknown symbol type")
            self.symbol(name).type=types[t]
        elif action=="symbol_size":
            s=self.symbol(args[0]);s.size_expr=(args[1],self.current.name,self.current.size)
        elif action=="define_constant":
            name=check_name(args[0])
            if name in self.symbols or name in self.constants:raise Error("duplicate constant")
            self.constants[name]=(args[1],self.current.name,self.current.size)
        elif action=="assertion":self.reserve("assert",args[0],0,ln)
        elif action=="structured_instruction":
            text=args[0].strip();m=re.match(r"([A-Za-z_][A-Za-z0-9_]*)\s+(.*)\Z",text)
            if not m:raise Error("expected .op NAME {operands}")
            self.record(m[1],_json(m[2]),ln)
        elif action=="explicit_relocation":
            if not self.object or self.current.nobits:raise Error("explicit relocation requires relocatable initialized section")
            width=self.absolute(args[0]);typ=self.absolute(args[1])
            if width not in (1,2,4,8) or not 0<=typ<1<<32:raise Error("invalid relocation extent")
            self.reserve("reloc",(width,typ,args[2]),width,ln)
        elif action=="define_struct":
            name=check_name(args[0])
            if name in self.structures:raise Error("duplicate structure")
            offset=0;alignment=1;fields={}
            for item in args[1:]:
                m=re.fullmatch(r"([A-Za-z_][A-Za-z0-9_]*)\s*:\s*([A-Za-z_][A-Za-z0-9_]*)(?:\[([0-9]+)\])?",item)
                if not m or m[1] in fields:raise Error("invalid/duplicate structure field")
                ty=m[2];n=integer(m[3]) if m[3] else 1
                if not 1<=n<=1024:raise Error("structure field extent")
                if ty in self.structures:
                    child=self.structures[ty];size,a=child.size,child.alignment
                elif ty=="ptr":size=a=(self.bits+7)//8
                elif re.fullmatch(r"[ui](8|16|32|64)",ty):size=int(ty[1:])//8;a=size
                else:raise Error(f"unknown structure field type {ty}")
                offset=align(offset,a);fields[m[1]]={"offset":offset,"size":size*n,"type":ty,"count":n}
                offset+=size*n;alignment=max(alignment,a)
            size=align(offset,alignment);self.structures[name]=Struct(name,size,alignment,fields)
            for k,v in [(name+".size",size),(name+".align",alignment),*((name+"."+n,f["offset"]) for n,f in fields.items())]:
                if k in self.constants or k in self.symbols:raise Error("structure constant collision")
                self.constants[k]=(v,self.current.name,self.current.size)
        elif action=="instantiate_struct":
            if args[0] not in self.structures:raise Error("unknown structure")
            s=self.structures[args[0]]
            self.action("align",[s.alignment],ln);self.label(args[1]);self.symbol(args[1]).type=1;self.symbol(args[1]).size=s.size
            self.zero(s.size,ln)
        elif action=="debug_file":
            self.debug_file=literal_string(args[0])
        elif action=="debug_loc":
            line=self.absolute(args[0]);col=self.absolute(args[1]) if len(args)>1 else 0
            if not 1<=line<1<<31 or not 0<=col<1<<31:raise Error("invalid debug location")
            self.debug_line=(line,col)
        elif action=="debug_var":
            name,t=map(check_name,args)
            scalar_type(t,(self.bits+7)//8)
            if name in self.debug_types:raise Error("duplicate debug variable")
            self.debug_types[name]=(t,ln)
        elif custom and action in self.a.registry.handlers:
            self.a.registry.handlers[action](DirectiveContext(self,ln),*args)
        else:raise Error(f"unknown directive action {action}")
    def record(self,name,operands,ln):
        if name not in self.target.operations or type(operands) is not dict:raise Error("unknown/malformed target operation")
        op=self.target.operations[name]
        if self.current.nobits:raise Error("instruction in NOBITS section")
        if op["encoding"] is not None:
            inst=next(i for i in self.db["instructions"] if i["name"]==op["encoding"])
            self.reserve("instruction",[{"op":name,"operands":operands,"size":inst["width"]//8}],inst["width"]//8,ln)
        else:
            rec=self.target.record(name,operands)
            data=self.target.encode(self.target.program([rec])) if op["wire"] else b""
            self.reserve("record",rec,len(data),ln)
    def _numeric(self,desc,token):
        if desc["kind"] in am.NUMERIC_OPERAND_KINDS:
            if desc["kind"] in {"value_id","type_id"} and token.startswith("%"):token=token[1:]
            if desc["kind"]=="register":
                regs=self.db.get("registers") or {}
                if token in regs.get("aliases",{}):return regs["aliases"][token]
                prefix=regs.get("prefix","")
                if prefix and token.startswith(prefix):token=token[len(prefix):]
            return integer(token)
        return literal_string(token) if token.startswith('"') else token
    def _text_record(self,line):
        matches=[]
        for op in self.target.operations.values():
            if op["encoding"] is not None or not op["assembly"]:continue
            parts=[];names=[]
            for literal,field,spec,conv in Formatter().parse(op["assembly"]):
                parts.append(re.sub(r"\\ ",r"\\s+",re.escape(literal)))
                if field is not None:
                    names.append(field);parts.append(r"([^\s,()\[\];]+)")
            m=re.fullmatch("".join(parts),line)
            if m:
                desc={x["name"]:x for x in op["operands"]}
                try:matches.append(self.target.record(op["name"],{k:self._numeric(desc[k],v) for k,v in zip(names,m.groups())}))
                except (Error,am.ArchMLError):pass
        return matches
    def _positional(self,line):
        m=re.match(r"(\S+)(?:\s+(.*))?\Z",line)
        if not m:return []
        mnemonic=m[1];raw=m[2] or ""
        toks=split_args(raw) if "," in raw else re.findall(r'"(?:\\.|[^"\\])*"|[^\s]+',raw)
        results=[]
        for op in self.target.operations.values():
            if op["encoding"] is not None or mnemonic not in (op["name"],op["mnemonic"]):continue
            desc=op["operands"];args={};pos=0
            try:
                for a in desc:
                    card=a["cardinality"]
                    if card in ("many","some"):
                        args[a["name"]]=[self._numeric(a,t) for t in toks[pos:]];pos=len(toks)
                    elif pos<len(toks):args[a["name"]]=self._numeric(a,toks[pos]);pos+=1
                    elif card!="optional":raise Error("missing operand")
                if pos==len(toks):results.append(self.target.record(op["name"],args))
            except (Error,am.ArchMLError):pass
        return results
    def instruction(self,line,ln):
        if self.a.syntax:line=self.a.syntax.normalize(line)
        if self.current.nobits:raise Error("instruction in NOBITS section")
        matches=self.target.codec.assembly_candidates(line)
        if matches:
            sizes={m["size"] for m in matches}
            if len(sizes)!=1:raise Error("ambiguous encoded instruction extent")
            self.reserve("instruction",[{"op":self.target.fixed[m["name"]],"operands":m["operands"],"size":m["size"]} for m in matches],sizes.pop(),ln)
            return
        candidates=self._text_record(line) or self._positional(line)
        if len(candidates)!=1:raise Error("ambiguous or unknown target instruction")
        self.record(candidates[0]["op"],candidates[0]["operands"],ln)
    def parse(self,lines):
        for ln in lines:
            try:
                text=ln.text
                while (m:=LABEL.match(text)):
                    self.label(m[1]);text=text[m.end():]
                if not text:continue
                d=parse_directive(text)
                if d:
                    directive=self.a.registry.get(d[0])
                    if directive.phase!="layout":raise Error("unexpanded directive")
                    args=[d[1]] if directive.action=="structured_instruction" else split_args(d[1])
                    for action,parameters in directive.plan(args):
                        self.action(action,parameters,ln)
                else:self.instruction(text,ln)
            except (Error,am.ArchMLError,ValueError,TypeError) as exc:raise Error(f"{ln.location()}: {exc}") from exc
    def resolved(self,raw,section,offset,relative=False):
        expr=self.affine(raw,section,offset)
        if relative:expr=expr.add(Affine(offset,(("@section:"+section,1),)),-1)
        return self.simplify(expr,raw=not self.object)
    def emit_reloc(self,item,width,raw,typ=None):
        relative=isinstance(raw,str) and raw.strip().startswith("@")
        if relative:raw=raw.strip()[1:]
        value=self.resolved(raw,item.section,item.offset,relative)
        expr=self.affine(raw,item.section,item.offset)
        # A nonlocal PC-relative symbol may be rebound by the linker. Retain
        # its relocation even if this particular definition is in the section.
        nonlocal_relative=(self.object and relative and len(expr.terms)==1 and
            expr.terms[0][0] in self.symbols and self.symbols[expr.terms[0][0]].binding!=0)
        if not value.terms and typ is None and not nonlocal_relative:return self.data_bytes(value.value,width)
        if not self.object:raise Error("unresolved relocation")
        # Preserve the exact source symbol for S+A or S+A-P; reject arbitrary
        # section-base expressions rather than fabricate an ELF relocation.
        if len(expr.terms)!=1 or expr.terms[0][1]!=1 or expr.terms[0][0].startswith("@section:"):
            raise Error("relocation requires a single symbol plus constant addend")
        name=expr.terms[0][0];s=self.symbol(name)
        if not s.defined and not s.external:raise Error(f"undeclared external {name}")
        if typ is None:typ=self.a.native.relocation_type(self.descriptor,self.machine,width,relative,relative)
        if not -(1<<63)<=expr.value<1<<63:raise Error("relocation addend overflow")
        self.relocs.append(Relocation(item.section,name,typ,width,item.offset,expr.value))
        return bytes(width)
    def data_bytes(self,value,width):
        bits=width*8
        if not -(1<<(bits-1))<=value<1<<bits:raise Error(f"data value does not fit {bits} bits")
        return (value&((1<<bits)-1)).to_bytes(width,self.endian)
    def encode_instruction(self,item):
        matches=[];errors=[]
        for c in item.payload:
            op=self.target.operations[c["op"]];args={}
            try:
                for desc in op["operands"]:
                    key=desc["name"]
                    if key not in c["operands"]:raise Error(f"missing operand {key}")
                    value=c["operands"][key]
                    if isinstance(value,str) and desc["kind"] in am.NUMERIC_OPERAND_KINDS:
                        relative=value.startswith("@");raw=value[1:] if relative else value
                        r=self.resolved(raw,item.section,item.offset,relative)
                        if self.object and relative:
                            expr=self.affine(raw,item.section,item.offset)
                            if any(n in self.symbols and self.symbols[n].binding!=0 for n,_ in expr.terms):
                                raise Error("nonlocal instruction reference requires a relocation provider")
                        if r.terms:raise Error("instruction relocation not represented by ArchML/ArchBFO; use data relocation or local relative label")
                        value=r.value
                    args[key]=value
                if args.keys()!=c["operands"].keys():raise Error("unexpected operand")
                rec=self.target.record(c["op"],args)
                data=self.target.encode(self.target.program([rec]))
                if len(data)!=item.size:raise Error("instruction size changed after layout")
                matches.append((rec,data))
            except (Error,am.ArchMLError) as exc:errors.append(str(exc))
        if len(matches)!=1:raise Error("ambiguous instruction" if matches else (errors[0] if errors else "no valid encoding"))
        return matches[0]
    def debug_variables(self):
        variables=[]
        for name,(type_name,origin) in self.debug_types.items():
            symbol=self.symbols.get(name)
            width=scalar_type(type_name,(self.bits+7)//8)[1]
            if (not symbol or not symbol.defined or symbol.type!=1 or symbol.size!=width
                    or symbol.section not in self.sections or not self.sections[symbol.section].flags&2):
                raise Error(f"{origin.location()}: debug variable {name} requires a defined, allocated object symbol of size {width}")
            variables.append((symbol,type_name))
        return variables
    def emit_debug(self,name,variables):
        address_bytes=self.bits//8
        names=list(self.sections)
        indices={section:i for i,section in enumerate(names)}
        sections={}
        ranges={}

        def extent(section,start,end):
            low,high=ranges.get(section,(start,end))
            ranges[section]=(min(low,start),max(high,end))

        if self.debug_rows:
            rows=[]
            for section,off,line,col,file in self.debug_rows:
                size=self.sections[section].size
                rows.append((indices[section],off,size,line,col,file))
                extent(section,off,size)
            data,sites=self.a.native.debug_line(rows,address_bytes,self.endian=="big")
            line=DebugSection(self.endian)
            line.data=data
            line.fixups=[Fixup(off,names[index],address_bytes,0) for index,off in sites]
            sections[".debug_line"]=line
        functions=[s for s in self.symbols.values() if s.defined and s.type==2 and s.size
                   and s.section in self.sections and self.sections[s.section].flags&4]
        for s in functions:
            extent(s.section,s.value,s.value+s.size)
        types={}
        if sections or functions or variables:
            try:
                types[4]=self.a.native.relocation_type(self.descriptor,self.machine,4,False,False)
            except Error as exc:
                # Preserve line-only output on descriptors with address-width
                # relocations but no unsigned 32-bit section-offset relocation.
                if str(exc)!="no compatible ArchBFO relocation policy":raise
            if 4 in types:
                sections.update(compile_unit(name,address_bytes,self.endian,bool(self.debug_rows),
                    [(section,*ranges[section]) for section in names if section in ranges],functions,variables))
        for section in sections:
            if section in self.sections:raise Error(f"debug section collision: {section}")
        for section,content in sections.items():
            data=bytes(content.data)
            indices[section]=len(indices)
            self.sections[section]=Section(section,0,1,False,len(data),data)
        anchors={}
        for section,content in sections.items():
            for fixup in content.fixups:
                if fixup.section not in anchors:
                    anchor=f"__aa_debug_section_{indices[fixup.section]}"
                    if anchor in self.symbols or anchor in self.constants:raise Error("debug symbol collision")
                    anchors[fixup.section]=anchor
                    self.symbols[anchor]=Symbol(anchor,fixup.section,0,defined=True)
                if fixup.width not in types:
                    types[fixup.width]=self.a.native.relocation_type(self.descriptor,self.machine,fixup.width,False,False)
                self.relocs.append(Relocation(section,anchors[fixup.section],types[fixup.width],
                    fixup.width,fixup.offset,fixup.addend))
    def run(self,lines,name):
        self.parse(lines)
        pos=self.base
        for s in self.sections.values():
            s.base=(pos+s.alignment-1)&-s.alignment if not self.object else 0
            if s.base+s.size>1<<self.bits:raise Error("section exceeds target address space")
            if not self.object:pos=s.base+s.size
        if (not self.object and pos-self.base>MAX) or sum(s.size for s in self.sections.values())>MAX:raise Error("total output size limit")
        # Force every constant to resolve, detecting cycles even if unused.
        for n in self.constants:
            expr=self.affine(n)
            if any(not k.startswith("@section:") and k not in self.symbols for k,_ in expr.terms):
                raise Error(f"undefined symbol in constant {n}")
            self.simplify(expr,raw=not self.object)
        for s in self.symbols.values():
            if not s.defined and not s.external:raise Error(f"undefined symbol {s.name}")
            if not self.object and not s.defined:raise Error(f"undefined raw symbol {s.name}")
            if s.size_expr:
                raw,sec,off=s.size_expr;s.size=self.simplify(self.affine(raw,sec,off),raw=not self.object).absolute()
                if not 0<=s.size<=MAX:raise Error("invalid symbol size")
            if s.defined and s.section in self.sections and s.size>self.sections[s.section].size-s.value:
                raise Error("symbol size outside section")
        variables=self.debug_variables()
        buffers={s.name:bytearray() for s in self.sections.values()}
        data_nodes=False
        for item in self.items:
            try:
                k=item.kind;rec=None
                if k=="instruction":rec,data=self.encode_instruction(item)
                elif k=="record":
                    rec=item.payload;op=self.target.operations[rec["op"]]
                    if not op["wire"] and self.format not in {"tir","text"}:raise Error("textual target operation has no binary codec")
                    data=self.target.encode(self.target.program([rec])) if op["wire"] else b""
                elif k=="data":data=self.emit_reloc(item,*item.payload);data_nodes=True
                elif k=="reloc":
                    w,t,raw=item.payload;data=self.emit_reloc(item,w,raw,t);data_nodes=True
                elif k=="fill":data=bytes([item.payload])*item.size;data_nodes|=bool(item.size)
                elif k=="bytes":data=item.payload;data_nodes=True
                elif k=="assert":
                    if not self.simplify(self.affine(item.payload,item.section,item.offset),raw=not self.object).absolute():raise Error("assembly assertion failed")
                    data=b""
                else:raise Error("invalid assembly item")
                if len(data)!=item.size:raise Error("layout/emission size mismatch")
                if not self.sections[item.section].nobits:
                    if len(buffers[item.section])!=item.offset:raise Error("section cursor mismatch")
                    buffers[item.section].extend(data)
                if rec:self.records.append(rec)
                self.listing.append({"section":item.section,"offset":item.offset,"size":item.size,"bytes":data.hex(),
                    "source":item.origin.text,"file":item.origin.file,"line":item.origin.line,"trace":list(item.origin.trace),"record":rec})
                if item.origin.position:self.listing[-1]["origin"]=vars(item.origin.position).copy()
            except (Error,am.ArchMLError,ValueError,TypeError) as exc:raise Error(f"{item.origin.location()}: {exc}") from exc
        for s in self.sections.values():s.data=bytes(buffers[s.name])
        if self.format in {"tir","text"}:
            if data_nodes or self.relocs:raise Error("data/padding cannot be represented in target-instruction IR")
            program=self.target.program(self.records)
            artifact=(json.dumps(program,indent=2,sort_keys=True)+"\n").encode() if self.format=="tir" else self.target.render(program).encode()
        elif self.object:
            if self.debug:self.emit_debug(name,variables)
            artifact=self.a.native.object(self.format,self.descriptor,self.bits,self.endian=="big",self.machine,self.flags,
                list(self.sections.values()),list(self.symbols.values()),self.relocs)
        else:
            raw=bytearray()
            for s in self.sections.values():
                gap=s.base-self.base-len(raw)
                if gap<0:raise Error("raw layout overlapping sections")
                raw.extend(bytes(gap));raw.extend(bytes(s.size) if s.nobits else s.data)
            artifact=bytes(raw)
            if self.format=="spirv":
                if "SPIR-V" not in self.target.model["container"] or data_nodes or len(self.sections)!=1 or self.endian!="little":raise Error("SPIR-V container requires instruction records only")
                bound=self.bound
                if type(bound) is not int or not 1<=bound<=0x3fffff:raise Error("explicit valid SPIR-V ID bound required")
                for rec in self.records:
                    desc=self.target.operations[rec["op"]]
                    for arg in desc["operands"]:
                        if arg["kind"] not in {"type_id","value_id"}:continue
                        if arg["name"] not in rec["operands"]:continue
                        val=rec["operands"][arg["name"]];values=val if isinstance(val,list) else [val]
                        if any(not 0<x<bound for x in values):raise Error("SPIR-V ID outside declared module bound")
                version=self.spirv_version or ("1.2" if self.target.architecture=="SYCLSPIRV64OpenCL" else "1.0")
                if not re.fullmatch(r"1\.[0-6]",version):raise Error("invalid SPIR-V version")
                artifact=b"".join(x.to_bytes(4,"little") for x in (0x07230203,0x00010000+(int(version[-1])<<8),0,bound,0))+artifact
        return AssemblyResult(self.target.architecture,self.target.fingerprint,self.format,artifact,tuple(self.sections.values()),tuple(self.symbols.values()),tuple(self.relocs),tuple(self.records),tuple(self.listing),tuple(lines),dict(self.structures))
