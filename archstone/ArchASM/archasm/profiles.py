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
    def arguments(self,args):
        if not self.minimum<=len(args)<=self.maximum:raise Error(f".{self.name} expects {self.minimum}..{self.maximum} arguments")
        result=[]
        for x in self.parameters:
            if x=="$args":result.extend(args)
            elif isinstance(x,str) and re.fullmatch(r"\$[1-9][0-9]*",x):
                i=int(x[1:])-1
                if i>=len(args):raise Error(f".{self.name} missing argument {i+1}")
                result.append(args[i])
            else:result.append(x)
        return result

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
            if phase not in {"layout","expand"} or not 0<=lo<=hi<=4096 or type(args) is not list or len(args)>128 or any(type(x) not in (str,int,bool) for x in args):
                raise Error("invalid directive declaration")
            if name in candidate:raise Error(f"duplicate directive {name}")
            candidate[name]=Directive(name,phase,lo,hi,action,tuple(args))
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
    def __init__(self,source,db,native,neotmg=None):
        lines=compile_dsl(source,BASE/"syntax"/"Syntax.nt",neotmg)
        if not lines or not lines[0].startswith("profile|"):raise Error("missing syntax profile")
        _,self.name,self.target,options=lines[0].split("|",3)
        if self.target!=db["architecture"]:raise Error("syntax profile target mismatch")
        options=_json(options)
        if type(options) is not dict or set(options)!={"register_prefix","immediate_prefix","fallback"} or type(options["fallback"]) is not bool or any(not isinstance(options[k],str) or len(options[k])>1 or options[k] not in ("","%","$","#") for k in ("register_prefix","immediate_prefix")):
            raise Error("invalid syntax profile options")
        self.options=options;self.db=db
        self.forms=[];self.render=[];self.mnemonics=set()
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
        self.parser=native.syntax(self.forms) if self.forms else None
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
        # The profile's prefix is stripped only for a recognized register or
        # immediate, never blindly from a user-controlled string.
        pattern=re.compile(r"\s*(,|\(|\)|\[|\]|[^\s,()\[\]]+)")
        pos=0
        while pos<len(rest):
            match=pattern.match(rest,pos)
            if not match:
                if rest[pos:].strip():raise Error("invalid syntax token")
                break
            raw=match[1];pos=match.end();value=raw
            stripped=raw[len(rp):] if (not rp or raw.startswith(rp)) else None
            if stripped is not None and reg and (stripped in reg["aliases"] or re.fullmatch(re.escape(reg["prefix"])+r"[0-9]+",stripped)):
                token="REG";value=stripped
            elif (not ip or raw.startswith(ip)) and re.fullmatch(r"[+-]?(?:0[xX][0-9a-fA-F]+|0[bB][01]+|0[oO][0-7]+|[0-9]+)",raw[len(ip):]):
                token="IMM";value=raw[len(ip):]
            else:token=raw
            tokens.append(token);values.append(value)
        chosen=self.parser.match(tokens) if self.parser else None
        if chosen is None:
            if self.options["fallback"]:return text
            raise Error(f"{self.name} instruction syntax rejected")
        return re.sub(r"\$([0-9]+)",lambda m:values[int(m[1])-1],self.render[chosen])
