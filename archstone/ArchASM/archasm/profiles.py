"""NeoTMG-compiled directive plans and LibLR syntax profiles."""
from __future__ import annotations
from dataclasses import dataclass
import json
import re
import subprocess
from pathlib import Path
import os
from .native import Error

BASE=Path(__file__).resolve().parents[1]
def _repo():
    p=BASE.parents[1]
    return p
def default_neotmg():
    for path in (os.environ.get("ARCHASM_NEOTMG"),_repo()/"cornerstone"/"NeoTMG"/"bin"/"neotmg",BASE/"neotmg"/"bin"/"neotmg"):
        if path and Path(path).is_file():return Path(path)
    raise Error("NeoTMG executable not found")
def _json(s):
    def pairs(items):
        d={}
        for k,v in items:
            if k in d:raise Error(f"duplicate JSON key {k}")
            d[k]=v
        return d
    return json.loads(s,object_pairs_hook=pairs,parse_constant=lambda x:(_ for _ in ()).throw(Error("nonfinite JSON value")))
def compile_dsl(source,grammar,neotmg=None):
    if not isinstance(source,str) or len(source.encode())>262144 or "\0" in source:
        raise Error("DSL source limit")
    p=subprocess.run([str(Path(neotmg or default_neotmg()).resolve(strict=True)),"translate",
        str(grammar),"--full","--steps","1000000"],input=source.strip().encode(),capture_output=True,timeout=10)
    if p.returncode:raise Error("NeoTMG: "+p.stderr.decode("utf-8","replace").strip())
    if len(p.stdout)>1048576:raise Error("DSL output limit")
    return p.stdout.decode("utf-8").splitlines()

@dataclass(frozen=True)
class Directive:
    name:str
    phase:str
    minimum:int
    maximum:int
    action:str
    parameters:tuple
    actions:tuple|None=None
    def arguments(self,args):
        return self._arguments(self.parameters,args)
    def _arguments(self,parameters,args):
        if not self.minimum<=len(args)<=self.maximum:raise Error(f".{self.name} expects {self.minimum}..{self.maximum} arguments")
        result=[]
        for x in parameters:
            if x=="$args":result.extend(args)
            elif isinstance(x,str) and re.fullmatch(r"\$[1-9][0-9]*",x):
                i=int(x[1:])-1
                if i>=len(args):raise Error(f".{self.name} missing argument {i+1}")
                result.append(args[i])
            else:result.append(x)
        return result
    def plan(self,args):
        if self.actions is None:return [(self.action,self.arguments(args))]
        # Resolve all substitutions before executing any action.
        if any(sum(len(args) if x=="$args" else 1 for x in parameters)>4096
               for _,parameters in self.actions):
            raise Error(f".{self.name} sequence action argument limit")
        return [(action,self._arguments(parameters,args)) for action,parameters in self.actions]

class DirectiveRegistry:
    def __init__(self,neotmg=None,standard=True):
        self.neotmg=neotmg
        self.directives={}
        self.handlers={}
        if standard:self.load((BASE/"directives"/"standard.asmdir").read_text())
    def load(self,source):
        candidate=dict(self.directives)
        for line in compile_dsl(source,BASE/"directives"/"Directives.nt",self.neotmg):
            name,phase,mi,ma,action,payload=line.split("|",5)
            lo,hi=int(mi),int(ma);args=_json(payload)
            if phase not in {"layout","expand"} or not 0<=lo<=hi<=4096 or type(args) is not list or len(args)>128:
                raise Error("invalid directive declaration")
            actions=None
            if action=="sequence" and any(type(x) in (list,dict) for x in args):
                if phase!="layout" or len(args)>32:raise Error("invalid directive sequence")
                actions=[]
                for row in args:
                    if (type(row) is not list or len(row)!=2 or type(row[0]) is not str
                        or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*",row[0])
                        or row[0]=="structured_instruction" or type(row[1]) is not list
                        or len(row[1])>128 or any(type(x) not in (str,int,bool) for x in row[1])):
                        raise Error("invalid directive sequence action")
                    actions.append((row[0],tuple(row[1])))
                actions=tuple(actions);args=[]
            elif any(type(x) not in (str,int,bool) for x in args):
                raise Error("invalid directive declaration")
            if name in candidate:raise Error(f"duplicate directive {name}")
            candidate[name]=Directive(name,phase,lo,hi,action,tuple(args),actions)
        self.directives=candidate
    def register_action(self,name,handler):
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*",name) or not callable(handler) or name in self.handlers:
            raise Error("invalid/duplicate directive SDK handler")
        self.handlers[name]=handler
    def register(self,name,minimum,maximum,handler):
        if name in self.directives:raise Error("duplicate directive")
        if not 0<=minimum<=maximum<=4096:raise Error("invalid arity")
        action="sdk_"+name;self.register_action(action,handler)
        self.directives[name]=Directive(name,"layout",minimum,maximum,action,("$args",))
    def get(self,name):
        if name not in self.directives:raise Error(f"unknown directive .{name}")
        return self.directives[name]

class SyntaxProfile:
    """Compile forms with optional single-character dialect punctuation.

    The optional ``punctuation`` list may contain distinct characters from
    ``+-*{}!:=``. Each is a separate literal token even without whitespace;
    for example a form can match ``[REG+IMM]``. The original delimiters
    remain enabled and omitted punctuation preserves legacy tokenization.
    Splitting ``+`` or ``-`` also splits signs on numeric literals.
    """
    CAPTURES={"REG","IMM"}

    def __init__(self,source,db,native,neotmg=None):
        lines=compile_dsl(source,BASE/"syntax"/"Syntax.nt",neotmg)
        if not lines or not lines[0].startswith("profile|"):raise Error("missing syntax profile")
        _,self.name,self.target,options=lines[0].split("|",3)
        if self.target!=db["architecture"]:raise Error("syntax profile target mismatch")
        options=_json(options)
        required={"register_prefix","immediate_prefix","fallback"}
        if type(options) is not dict or not required<=set(options) or set(options)-required-{"punctuation"} or type(options["fallback"]) is not bool or any(not isinstance(options[k],str) or len(options[k])>1 or options[k] not in ("","%","$","#") for k in ("register_prefix","immediate_prefix")):
            raise Error("invalid syntax profile options")
        punctuation=options.get("punctuation",[])
        if type(punctuation) is not list or any(type(c) is not str or len(c)!=1 or c not in "+-*{}!:=" for c in punctuation) or len(set(punctuation))!=len(punctuation):
            raise Error("invalid syntax profile punctuation")
        self.options=options;self.db=db
        builtin={"amd64-gas","amd64-intel","aarch64","riscv64im-gas","riscv64-gas","riscv32-gas"}
        self.stock=(self.name in builtin and source==(BASE/"syntax"/(self.name+".asmsyn")).read_text(encoding="utf-8"))
        delimiters=",()[]"+"".join(punctuation)
        chars=re.escape(delimiters)
        self.token_pattern=re.compile(r"\s*(["+chars+r"]|[^\s"+chars+r"]+)")
        self.forms=[];self.render=[];self.mnemonics=set()
        grammar=[]
        for line in lines[1:]:
            tag,mnemonic,body=line.split("|",2);obj=_json(body)
            if tag!="form" or type(obj) is not dict or set(obj)!={"tokens","render"} or not isinstance(obj["tokens"],list) or not isinstance(obj["render"],str):
                raise Error("invalid syntax form")
            tokens=obj["tokens"];render=obj["render"]
            if len(tokens)>127 or any(not isinstance(t,str) or not t or len(t)>128 for t in tokens) or len(render)>4096 or "\n" in render:
                raise Error("syntax form limit")
            for n in re.findall(r"\$([0-9]+)",render):
                if not 1<=int(n)<=len(tokens):raise Error("syntax capture index out of range")
            self.forms.append([mnemonic,*tokens]);self.render.append(render);self.mnemonics.add(mnemonic)
            # A literal token from source must never impersonate a typed capture.
            encoded=[("capture:" if token in self.CAPTURES else "literal:")+token for token in tokens]
            grammar.append([mnemonic,*encoded])
        self.parser=native.syntax(grammar) if grammar else None
    def normalize(self,text):
        # Lex a strict, finite token alphabet. Addressing-form semantics remain
        # in ArchML; unknown forms may pass only to its own parser.
        m=re.match(r"([^\s]+)(?:\s+(.*))?$",text)
        if not m:return text
        mnemonic=m[1];rest=m[2] or ""
        if mnemonic not in self.mnemonics:
            if self.options["fallback"]:return text
            raise Error(f"unrecognized {self.name} mnemonic {mnemonic}")
        tokens=[mnemonic];values=[]
        reg=self.db.get("registers") or {}
        rp=self.options["register_prefix"];ip=self.options["immediate_prefix"]
        register=re.compile(re.escape(reg["prefix"])+r"([0-9]+)") if reg else None
        register_digits=len(str(reg["count"]-1)) if reg else 0
        # The profile's prefix is stripped only for a recognized register or
        # immediate, never blindly from a user-controlled string.
        pos=0
        while pos<len(rest):
            match=self.token_pattern.match(rest,pos)
            if not match:
                if rest[pos:].strip():raise Error("invalid syntax token")
                break
            raw=match[1];pos=match.end();value=raw
            stripped=raw[len(rp):] if (not rp or raw.startswith(rp)) else None
            numbered=register.fullmatch(stripped) if register and stripped is not None else None
            digits=(numbered[1].lstrip("0") or "0") if numbered else ""
            valid_number=digits and len(digits)<=register_digits and int(digits)<reg["count"]
            if reg and (stripped in reg["aliases"] or valid_number):
                token="capture:REG";value=stripped
            elif (not ip or raw.startswith(ip)) and re.fullmatch(r"[+-]?(?:0[xX][0-9a-fA-F]+|0[bB][01]+|0[oO][0-7]+|[0-9]+)",raw[len(ip):]):
                token="capture:IMM";value=raw[len(ip):]
            else:token="literal:"+raw
            tokens.append(token);values.append(value)
        chosen=self.parser.match(tokens) if self.parser else None
        if chosen is None:
            if self.options["fallback"]:return text
            raise Error(f"{self.name} instruction syntax rejected")
        return re.sub(r"\$([0-9]+)",lambda m:values[int(m[1])-1],self.render[chosen])
