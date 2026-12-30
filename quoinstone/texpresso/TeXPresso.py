#!/usr/bin/env python3
"""TeXPresso: a Scheme-to-plain-e-TeX program compiler.

Requires Python 3.10+, sexpdata, PyYAML. Run --help.
The generated program runs in e-TeX, pdfTeX or LuaTeX in plain format,
without Python, shell escape, LaTeX, or an external Scheme interpreter.
See accompanying README for the implemented R5RS profile and hatch contracts.
"""
from __future__ import annotations
import argparse
import collections
import dataclasses
import fractions
import hashlib
import json
import pathlib
import re
import sys
from typing import Any

try:
    import sexpdata
    import yaml
except ImportError as e:
    raise SystemExit("Install dependencies: python3 -m pip install sexpdata PyYAML") from e

class CompileError(Exception):
    pass

def need(ok, msg):
    if not ok:
        raise CompileError(msg)

@dataclasses.dataclass(frozen=True)
class Id:
    name: str
    marks: tuple[int, ...] = ()
    def __str__(self): return self.name

@dataclasses.dataclass(frozen=True)
class Char:
    code: int

@dataclasses.dataclass(frozen=True)
class Vector:
    values: tuple

@dataclasses.dataclass(frozen=True)
class Dotted:
    head: tuple
    tail: Any

class Uninitialized:
    pass

UNINIT = Uninitialized()
U = Id("unspecified")
ELL = Id("...")
SPECIAL = {
    "quote", "quasiquote", "unquote", "unquote-splicing", "if", "begin", "lambda",
    "set!", "define", "letrec", "define-syntax", "let-syntax", "letrec-syntax", "syntax-rules",
    "light-hatch", "hard-hatch", "tex:prelude", "tex:epilogue", "tex:export",
    "tex:integer", "tex:dimension", "tex:capture", "tex:literal", "tex:emit", "tex:log",
}
def S(x): return Id(x)

def read_scheme(source: str):
    """Normalize R5RS reader extensions, then parse via sexpdata.

    The normalization handles reader prefixes, vectors, characters and exact
    radix numbers (sexpdata itself is a Lisp rather than a Scheme reader).
    """
    toks = []
    i = 0
    while i < len(source):
        c = source[i]
        if c.isspace():
            i += 1; continue
        if c == ";":
            j = source.find("\n", i)
            i = len(source) if j < 0 else j + 1
            continue
        if c == '"':
            j = i + 1
            val = []
            while j < len(source) and source[j] != '"':
                if source[j] == "\\":
                    j += 1
                    need(j < len(source) and source[j] in '\\"',
                         "R5RS string escape must be backslash or quote")
                val.append(source[j]); j += 1
            need(j < len(source), "unterminated string")
            # sexpdata's own string printer gives the corresponding parser syntax.
            toks.append(("string", sexpdata.dumps("".join(val))))
            i = j + 1; continue
        if source.startswith("#\\", i):
            j = i + 2
            need(j < len(source), "incomplete character literal")
            if source[j].isspace() or source[j] in "()'`\",;":
                atom = source[j]; j += 1
            else:
                k = j
                while j < len(source) and not source[j].isspace() and source[j] not in "()'`\",;":
                    j += 1
                atom = source[k:j]
            n = {"space": 32, "newline": 10}.get(atom.lower(), ord(atom) if len(atom)==1 else -1)
            need(1 <= n <= 127, f"unsupported character literal {atom!r}; ASCII profile")
            toks.append(("datum", f"(TPREADERCHAR {n})")); i = j; continue
        if source.startswith("#(", i):
            toks.append(("vector", "")); i += 2; continue
        if source.startswith(",@", i):
            toks.append(("prefix", "unquote-splicing")); i += 2; continue
        if c in "'`,":
            toks.append(("prefix", {"'":"quote", "`":"quasiquote", ",":"unquote"}[c])); i+=1; continue
        if c in "()":
            toks.append((c,c)); i+=1; continue
        j=i
        while j<len(source) and not source[j].isspace() and source[j] not in "()'`\",;": j+=1
        need(j>i, f"invalid reader character at offset {i}")
        atom=source[i:j]
        # Wrap every atom: sexpdata must not reinterpret Scheme numbers or identifiers.
        toks.append(("datum", "(TPREADERATOM "+sexpdata.dumps(atom)+")")); i=j
    pos=0
    def datum():
        nonlocal pos
        need(pos<len(toks),"unexpected end of datum")
        k,v=toks[pos]; pos+=1
        if k=="prefix": return "(TPREADERPREFIX "+sexpdata.dumps(v)+" "+datum()+")"
        if k in ("(","vector"):
            children=[]
            while pos<len(toks) and toks[pos][0]!=")": children.append(datum())
            need(pos<len(toks),"unclosed list"); pos+=1
            return ("(TPREADERVECTOR " if k=="vector" else "(")+" ".join(children)+")"
        need(k!=")","unexpected closing parenthesis")
        return v
    forms=[]
    while pos<len(toks): forms.append(datum())
    try:
        tree=sexpdata.loads("("+" ".join(forms)+")",nil=None,true=None,false=None)
    except Exception as e:
        raise CompileError(f"sexpdata reader: {e}") from e
    def atom(a):
        if a.lower() in ("#t","#f"): return a.lower()=="#t"
        radix=10; text=a; exact=True; explicit_exact=False
        for _ in range(2):
            if len(text)>=2 and text[0]=="#" and text[1].lower() in "bodxei":
                ch=text[1].lower();text=text[2:]
                if ch in "bodx": radix={"b":2,"o":8,"d":10,"x":16}[ch]
                else: exact=ch=="e";explicit_exact=exact
            else: break
        if re.fullmatch(r"[+-]?[0-9a-fA-F]+(?:/[+-]?[0-9a-fA-F]+)?",text):
            try:
                parts=text.split("/")
                n=int(parts[0],radix); d=int(parts[1],radix) if len(parts)==2 else 1
            except ValueError: pass
            else:
                need(exact,"inexact numbers are not implemented")
                need(d!=0,"zero denominator in literal")
                return fractions.Fraction(n,d)
        if explicit_exact and radix==10 and re.fullmatch(r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?",text):
            need(len(text)<64 and ("e" not in text.lower() or abs(int(text.lower().split("e")[1]))<=12),"exact decimal outside numeric profile")
            return fractions.Fraction(text)
        if re.match(r"^(?:[+-]?(?:\d|\.\d)|#[bodxei])",a,re.I):
            raise CompileError(f"unsupported or malformed numeric literal {a}")
        need(not a.startswith("#"),f"unsupported reader syntax {a}")
        return S(a.lower())
    def convert(x):
        if isinstance(x,list):
            if x and isinstance(x[0],sexpdata.Symbol):
                tag=x[0].value()
                if tag=="TPREADERCHAR": return Char(x[1])
                if tag=="TPREADERATOM": return atom(x[1])
                if tag=="TPREADERPREFIX": return [S(x[1]),convert(x[2])]
                if tag=="TPREADERVECTOR":
                    v=tuple(convert(q) for q in x[1:])
                    need(S(".") not in v,"dot in vector literal")
                    return Vector(v)
            y=[convert(q) for q in x]
            dots=[i for i,q in enumerate(y) if q==S(".")]
            if dots:
                need(len(dots)==1 and dots[0]==len(y)-2 and dots[0]>0,"malformed dotted list")
                return Dotted(tuple(y[:dots[0]]),y[-1])
            return y
        return x
    return [convert(e) for e in tree]

@dataclasses.dataclass
class Binding:
    kind: str
    value: Any

class Env:
    def __init__(self,parent=None):
        self.parent=parent
        self.bindings={}
    def put(self,key,value): self.bindings[key]=value
    def snapshot(self):
        e=Env(self.parent.snapshot() if self.parent else None)
        e.bindings=self.bindings.copy();return e
    def direct(self,key):
        e=self
        while e:
            if key in e.bindings: return e.bindings[key]
            e=e.parent
        return None

class Transformer:
    """syntax-rules with lexical definition-site bindings, nested ellipses,
    dotted patterns and binding-sensitive literal identifiers."""
    def __init__(self, spec, env):
        need(isinstance(spec,list) and len(spec)>=3 and isinstance(spec[0],Id) and spec[0].name=="syntax-rules",
             "expected (syntax-rules (literals ...) (pattern template) ...)")
        need(isinstance(spec[1],list) and all(isinstance(x,Id) for x in spec[1]),
             "syntax-rules literals must be identifiers")
        self.lits=set(spec[1]); self.env=env;self.rules=[]
        for r in spec[2:]:
            need(isinstance(r,list) and len(r)==2,"malformed syntax-rules clause")
            p,t=r
            need(isinstance(p,(list,Dotted)) and (p.head if isinstance(p,Dotted) else p),
                 "macro pattern must have a keyword")
            # Replace the keyword with a wildcard; it is not a pattern variable.
            if isinstance(p,Dotted): p=Dotted((S("_"),*p.head[1:]),p.tail)
            else: p=[S("_"),*p[1:]]
            ranks={}
            self.ranks(p,0,ranks)
            self.rules.append((p,t,ranks))
    def ranks(self,p,d,out):
        if isinstance(p,Id):
            if p not in self.lits and p.name not in ("_","..."):
                need(p not in out,f"duplicate pattern variable {p}")
                out[p]=d
        elif isinstance(p,(list,Dotted,Vector)):
            seq=p.head if isinstance(p,Dotted) else p.values if isinstance(p,Vector) else p
            i=0
            while i<len(seq):
                need(seq[i]!=ELL,"misplaced ellipsis")
                repeat=i+1<len(seq) and seq[i+1]==ELL
                self.ranks(seq[i],d+repeat,out);i+=1+repeat
            if isinstance(p,Dotted): self.ranks(p.tail,d,out)
    def apply(self,call,use,compiler):
        def parts(x):
            if isinstance(x,Dotted): return list(x.head),x.tail
            if isinstance(x,list): return x,[]
            return None
        for p,t,rank in self.rules:
            def match(p,x,path,cap,lens):
                if isinstance(p,Id):
                    if p.name=="_": return cap,lens
                    if p in self.lits:
                        if not isinstance(x,Id): return None
                        a=compiler.resolve(p,self.env); b=compiler.resolve(x,use)
                        return (cap,lens) if (a is b and (a is not None or p.name==x.name)) else None
                    if p in rank:
                        out=cap.copy();out[(p,path)]=x;return out,lens
                    return (cap,lens) if p==x else None
                if isinstance(p,Vector):
                    if not isinstance(x,Vector): return None
                    return seqmatch(list(p.values),list(x.values),[],[],path,cap,lens)
                if isinstance(p,(list,Dotted)):
                    xp=parts(x)
                    if xp is None: return None
                    pp,pt=parts(p);xx,xt=xp
                    return seqmatch(pp,xx,pt,xt,path,cap,lens)
                return (cap,lens) if p==x else None
            def allvars(x):
                if isinstance(x,Id): return {x} & rank.keys()
                if isinstance(x,Dotted): return allvars(list(x.head))|allvars(x.tail)
                if isinstance(x,Vector): return allvars(list(x.values))
                if isinstance(x,list): return set().union(*(allvars(q) for q in x))
                return set()
            def seqmatch(ps,xs,pt,xt,path,cap,lens):
                if not ps:
                    rem=xs if xt==[] else Dotted(tuple(xs),xt) if xs else xt
                    if pt==[]: return (cap,lens) if rem==[] else None
                    return match(pt,rem,path,cap,lens)
                if len(ps)>1 and ps[1]==ELL:
                    for n in range(len(xs),-1,-1):
                        ll=lens.copy()
                        for v in allvars(ps[0]): ll[(v,path)]=n
                        cc=cap; good=True
                        for j in range(n):
                            m=match(ps[0],xs[j],path+(j,),cc,ll)
                            if m is None: good=False;break
                            cc,ll=m
                        if good:
                            m=seqmatch(ps[2:],xs[n:],pt,xt,path,cc,ll)
                            if m is not None: return m
                    return None
                if not xs: return None
                m=match(ps[0],xs[0],path,cap,lens)
                return None if m is None else seqmatch(ps[1:],xs[1:],pt,xt,path,*m)
            m=match(p,call,(),{}, {})
            if m is None: continue
            cap,lens=m
            mark=compiler.fresh_mark(self.env)
            def instantiate(x,path):
                if isinstance(x,Id):
                    if x in rank:
                        n=rank[x]
                        need(len(path)>=n,f"missing ellipsis for {x}")
                        return cap[(x,path[:n])]
                    need(x!=ELL,"misplaced ellipsis in template")
                    return Id(x.name,x.marks+(mark,))
                if isinstance(x,(list,Dotted,Vector)):
                    seq=x.head if isinstance(x,Dotted) else x.values if isinstance(x,Vector) else x
                    out=[]; i=0
                    while i<len(seq):
                        if i+1<len(seq) and seq[i+1]==ELL:
                            counts={lens[(v,path)] for v in allvars(seq[i]) if (v,path) in lens}
                            need(len(counts)==1,"ellipsis requires equally sized pattern variable groups")
                            for j in range(next(iter(counts))): out.append(instantiate(seq[i],path+(j,)))
                            i+=2
                        else: out.append(instantiate(seq[i],path));i+=1
                    if isinstance(x,Dotted): return Dotted(tuple(out),instantiate(x.tail,path))
                    if isinstance(x,Vector): return Vector(tuple(out))
                    return out
                return x
            return instantiate(t,())
        raise CompileError(f"no syntax-rules pattern matches {call[0]}")

class Catalogue:
    def __init__(self,path):
        raw=pathlib.Path(path).read_bytes()
        self.digest=hashlib.sha256(raw).hexdigest()
        x=yaml.safe_load(raw)
        need(x.get("format")=="tex-primitive-semantic-catalogue-v2","expected semantic catalogue v2")
        self.entries={}
        for p in x["primitives"]:
            need(p["name"] not in self.entries,"duplicate catalogue primitive")
            need("formal_parameters" in p and "semantics" in p,"missing semantic primitive data")
            self.entries[p["name"]]=p
    def get(self,name,form):
        need(name in self.entries,f"unknown TeX primitive {name!r}")
        p=self.entries[name]
        need(form in p["formal_parameters"],f"{name}: form {form!r} not in {', '.join(p['formal_parameters'])}")
        return p,p["formal_parameters"][form]

# Primitive names are ordinary first-class Scheme procedures.
PRIMS = {
    "+":(0,-1), "-":(1,-1), "*":(0,-1), "/":(1,-1),
    "=":(2,-1),"<":(2,-1),">":(2,-1),"<=":(2,-1),">=":(2,-1),
    "quotient":(2,2),"remainder":(2,2),"modulo":(2,2),
    "numerator":(1,1),"denominator":(1,1),"abs":(1,1),
    "cons":(2,2),"car":(1,1),"cdr":(1,1),"set-car!":(2,2),"set-cdr!":(2,2),
    "null?":(1,1),"pair?":(1,1),"number?":(1,1),"integer?":(1,1),
    "boolean?":(1,1),"symbol?":(1,1),"string?":(1,1),"char?":(1,1),
    "vector?":(1,1),"procedure?":(1,1),"eq?":(2,2),"eqv?":(2,2),
    "not":(1,1),"list":(0,-1),"apply":(2,-1),
    "call-with-current-continuation":(1,1),"values":(0,-1),"call-with-values":(2,2),
    "display":(1,1),"write":(1,1),"newline":(0,0),
    "make-vector":(1,2),"vector":(0,-1),"vector-length":(1,1),
    "vector-ref":(2,2),"vector-set!":(3,3),
    "make-string":(1,2),"string":(0,-1),"string-length":(1,1),
    "string-ref":(2,2),"string-set!":(3,3),"char->integer":(1,1),"integer->char":(1,1),
    "symbol->string":(1,1),"string->symbol":(1,1),
    "string=?":(2,2),"char=?":(2,2),"char<?":(2,2),
    "tex:tokens?":(1,1),"tex:tokens->string":(1,1),"tex:render":(2,2),
    "error":(1,1),"unspecified":(0,0),
}

def tex_body(s):
    # A TeX macro definition must double parameter tokens, not the control
    # symbol \#. Preserve comments/newlines and all other literal tokens.
    out=[]; i=0
    while i<len(s):
        c=s[i]
        if c=="%":
            j=s.find("\n",i)
            if j<0: out.append(s[i:]+"\n");break
            out.append(s[i:j+1]);i=j+1;continue
        if c=="\\" and i+1<len(s):
            out.append(s[i:i+2]);i+=2;continue
        out.append("##" if c=="#" else c);i+=1
    return "".join(out)

def ascii_text(s):
    need(all(0<ord(c)<128 for c in s),"ASCII string/identifier profile")
    return s

class Compiler:
    def __init__(self,cat,stdlib=True,steps=1000000,module=False):
        self.cat=cat; self.stdlib=stdlib; self.steps=steps; self.module=module;self.exports={}
        self.root=Env();self.mark_env={};self.serial=0;self.marks=0
        self.code=[];self.constants={};self.init=[];self.prelude=[]; self.epilogue=[]
        self.hatches=[];self.expansions=0
        self.prim_ids={}
        for name in SPECIAL: self.root.put(S(name),Binding("core",name))
        for j,name in enumerate(PRIMS,1):
            b=self.bind(S(name),self.root);self.prim_ids[name]=(j,b.value)
        b=self.bind(S("call/cc"),self.root)
        self.alias=(self.prim_ids["call-with-current-continuation"][0],b.value)
    def fresh_mark(self,env):
        self.marks+=1;self.mark_env[self.marks]=env;return self.marks
    def resolve(self,key,env):
        b=env.direct(key)
        if b is not None: return b
        if key.marks: return self.resolve(Id(key.name,key.marks[:-1]),self.mark_env[key.marks[-1]])
        return None
    def bind(self,key,env):
        need(isinstance(key,Id),f"expected identifier, got {key!r}")
        self.serial+=1;b=Binding("var",self.serial);env.put(key,b);return b
    def emit(self,s):
        self.code.append(s);return len(self.code)
    def patch(self,i,s): self.code[i-1]=s
    def addr(self): return len(self.code)+1
    def head(self,x,env):
        while isinstance(x,list) and x and isinstance(x[0],Id):
            b=self.resolve(x[0],env)
            if not b or b.kind!="macro": break
            self.expansions+=1;need(self.expansions<=20000,"macro expansion budget exceeded")
            x=b.value.apply(x,env,self)
        return x
    def core(self,x,env):
        if isinstance(x,list) and x and isinstance(x[0],Id):
            b=self.resolve(x[0],env)
            if b and b.kind=="core": return b.value
    def literal(self,x):
        if x is UNINIT: return 0
        if type(x)==bool: return 2 if x else 1
        if isinstance(x,list) and not x:return 3
        key=None
        if isinstance(x,fractions.Fraction): key=("num",x)
        elif isinstance(x,Char): key=("char",x.code)
        elif isinstance(x,Id): key=("symbol",x.name)
        elif isinstance(x,str): key=("string",x)
        elif isinstance(x,(list,Dotted,Vector)):
            if isinstance(x,Vector):
                ids=[self.literal(v) for v in x.values]
                key=("vector",tuple(ids))
            else:
                seq=x.head if isinstance(x,Dotted) else x
                end=self.literal(x.tail) if isinstance(x,Dotted) else 3
                for e in reversed(seq):
                    a=self.literal(e);end=self.const(("pair",a,end))
                return end
        else: raise CompileError(f"unsupported literal {x!r}")
        return self.const(key)
    def const(self,key):
        if key in self.constants:return self.constants[key]
        i=len(self.constants)+5;self.constants[key]=i
        n=key[0]
        if n=="num":
            q=key[1];need(abs(q.numerator)<=2147483647 and 0<q.denominator<=2147483647,"number outside TeX exact range")
            code=rf"\TPconstant{{{i}}}{{1}}{{{q.numerator}}}{{{q.denominator}}}"
        elif n=="char":code=rf"\TPconstant{{{i}}}{{10}}{{{key[1]}}}{{0}}"
        elif n=="pair":code=rf"\TPconstant{{{i}}}{{4}}{{{key[1]}}}{{{key[2]}}}"
        elif n=="vector":
            code=rf"\TPconstant{{{i}}}{{11}}{{{len(key[1])}}}{{0}}"
            code+="".join(rf"\TPfield{{v}}{{{i}:{j}}}{{{v}}}" for j,v in enumerate(key[1]))
        elif n in ("string","symbol"):
            s=ascii_text(key[1]);tag=5 if n=="string" else 6
            code=rf"\TPconstant{{{i}}}{{{tag}}}{{{len(s)}}}{{0}}"
            code+="".join(rf"\TPfield{{v}}{{{i}:{j}}}{{{ord(c)}}}" for j,c in enumerate(s))
            if n=="symbol":code+=rf"\TPintern{{{i}}}"
        self.init.append(code);return i
    def definition(self,x):
        need(len(x)>=3,"malformed define")
        q=x[1]
        if isinstance(q,(list,Dotted)):
            h=q.head if isinstance(q,Dotted) else q
            need(h and isinstance(h[0],Id),"malformed procedure define")
            formals=Dotted(tuple(h[1:]),q.tail) if isinstance(q,Dotted) and len(h)>1 else q.tail if isinstance(q,Dotted) else h[1:]
            return h[0],[Id("lambda",(self.fresh_mark(self.root),)),formals,*x[2:]]
        need(isinstance(q,Id) and len(x)==3,"malformed variable define")
        return q,x[2]
    def ensure(self,env,key):
        b=env.bindings.get(key)
        if b and b.kind=="var": return b
        return self.bind(key,env)
    def decls(self,forms,env):
        for x in forms:
            if self.core(x,env)=="define":
                self.ensure(env,self.definition(x)[0])
    def body(self,forms,env,tail=False,top=False):
        self.decls(forms,env)
        flat=[]
        pending=list(forms)
        # Import definitions and transformers in source order. Predeclare
        # direct value definitions so mutual recursion has lexical scope.
        while pending:
            x=self.head(pending.pop(0),env)
            k=self.core(x,env)
            if k=="begin" and (top or not flat):
                pending=list(x[1:])+pending;self.decls(x[1:],env);continue
            if k=="define-syntax":
                need(len(x)==3 and isinstance(x[1],Id),"malformed define-syntax")
                b=Binding("macro",None);env.put(x[1],b)
                b.value=Transformer(x[2],env.snapshot())
                continue
            if k=="define":
                name,val=self.definition(x); b=self.ensure(env,name)
                flat.append(("define",b,val,env.snapshot()))
            elif k in ("tex:prelude","tex:epilogue"):
                need(top and len(x)==2 and isinstance(x[1],str),f"{k} only accepts a top-level literal string")
                (self.prelude if k=="tex:prelude" else self.epilogue).append(x[1])
            elif k=="tex:export":
                need(top and len(x)==5 and isinstance(x[1],str) and isinstance(x[2],Id) and
                     isinstance(x[3],list) and isinstance(x[4],Id),'use (tex:export "Macro" procedure (types ...) result-type) at top level')
                name=x[1];b=self.resolve(x[2],env)
                need(re.fullmatch(r"[A-Za-z]+",name) is not None and not name.startswith("TP") and name!="TeXPressoResult",
                     "export needs a nonreserved alphabetic TeX control word")
                need(name not in self.exports,f"duplicate TeX export {name}")
                need(b is not None and b.kind=="var","export must name a Scheme binding")
                types=[v.name for v in x[3] if isinstance(v,Id)]
                need(len(types)==len(x[3])<=9 and all(t in ("integer","dimension","string","tokens") for t in types),"invalid export argument signature")
                need(x[4].name in ("integer","dimension","boolean","string","tokens","value","void"),"invalid export result type")
                self.exports[name]=(b.value,types,x[4].name)
            else: flat.append(("expr",x,env.snapshot()))
        # Allocate internal bindings before initializers.
        for item in flat:
            if item[0]=="define":self.emit(rf"\TPdeclare{{{item[1].value}}}")
        if not flat:self.emit(r"\TPpush{4}");return
        if not top:
            n=0
            while n<len(flat) and flat[n][0]=="define": n+=1
            need(all(item[0]!="define" for item in flat[n:]),"internal definitions must precede expressions")
            for item in flat[:n]: self.expr(item[2],item[3])
            for item in reversed(flat[:n]):
                self.emit(rf"\TPset{{{item[1].value}}}");self.emit(r"\TPpop")
            flat=flat[n:]
            if not flat:self.emit(r"\TPpush{4}");return
        for i,item in enumerate(flat):
            last=i==len(flat)-1
            if item[0]=="define":
                self.expr(item[2],item[3])
                self.emit(rf"\TPset{{{item[1].value}}}")
            else:self.expr(item[1],item[2],tail and last)
            if not last:self.emit(r"\TPpop")
    def expr(self,x,env,tail=False):
        x=self.head(x,env)
        if isinstance(x,Id):
            b=self.resolve(x,env)
            need(b is not None and b.kind=="var",f"unbound/nonvalue identifier {x}")
            self.emit(rf"\TPload{{{b.value}}}");return
        if not isinstance(x,list):
            need(not isinstance(x,Dotted),"improper application")
            self.emit(rf"\TPpush{{{self.literal(x)}}}");return
        need(x,"empty application")
        k=self.core(x,env)
        if k=="quote":
            need(len(x)==2,"quote takes one datum");self.emit(rf"\TPpush{{{self.literal(x[1])}}}")
        elif k=="quasiquote":
            need(len(x)==2,"quasiquote takes one datum");self.expr(self.qq(x[1],1),env,tail)
        elif k=="if":
            need(len(x) in (3,4),"if takes 2 or 3 expressions")
            self.expr(x[1],env); j=self.emit("")
            self.expr(x[2],env,tail);end=self.emit("")
            self.patch(j,rf"\TPbranch{{{self.addr()}}}")
            if len(x)==4:self.expr(x[3],env,tail)
            else:self.emit(r"\TPpush{4}")
            self.patch(end,rf"\TPjump{{{self.addr()}}}")
        elif k=="begin":
            if not x[1:]:self.emit(r"\TPpush{4}")
            for j,e in enumerate(x[1:]):
                self.expr(e,env,tail and j==len(x)-2)
                if j<len(x)-2:self.emit(r"\TPpop")
        elif k=="lambda":
            need(len(x)>=3,"empty lambda body")
            desc=x[1];rest=None
            if isinstance(desc,Id): params=[];rest=desc
            elif isinstance(desc,Dotted):params=list(desc.head);rest=desc.tail
            else:need(isinstance(desc,list),"invalid formals");params=desc
            allp=params+([rest] if rest is not None else [])
            need(all(isinstance(q,Id) for q in allp) and len(set(allp))==len(allp),"invalid or duplicate formals")
            child=Env(env); ids=[self.bind(q,child).value for q in allp]
            clos=self.emit("");jump=self.emit("");entry=self.addr()
            self.emit(rf"\TParity{{{len(params)}}}{{{'-1' if rest is not None else len(params)}}}")
            for n in ids[:len(params)]:self.emit(rf"\TPbindarg{{{n}}}")
            if rest is not None:self.emit(rf"\TPbindrest{{{ids[-1]}}}")
            self.body(x[2:],child,tail=True);self.emit(r"\TPreturn")
            self.patch(clos,rf"\TPclosure{{{entry}}}");self.patch(jump,rf"\TPjump{{{self.addr()}}}")
        elif k=="letrec":
            need(len(x)>=3 and isinstance(x[1],list),"malformed letrec")
            child=Env(env); bindings=[]
            for spec in x[1]:
                need(isinstance(spec,list) and len(spec)==2 and isinstance(spec[0],Id),"malformed letrec binding")
                need(spec[0] not in child.bindings,"duplicate letrec binding")
                bindings.append((self.bind(spec[0],child).value,spec[1]))
            # A zero-argument closure gives letrec an independent environment.
            clos=self.emit("");jump=self.emit("");entry=self.addr()
            self.emit(r"\TParity{0}{0}")
            for bid,_ in bindings:self.emit(rf"\TPdeclare{{{bid}}}")
            for _,e in bindings:self.expr(e,child)
            for bid,_ in reversed(bindings):
                self.emit(rf"\TPset{{{bid}}}");self.emit(r"\TPpop")
            self.body(x[2:],child,tail=True);self.emit(r"\TPreturn")
            self.patch(clos,rf"\TPclosure{{{entry}}}");self.patch(jump,rf"\TPjump{{{self.addr()}}}")
            self.emit(rf"\TPcall{{0}}{{{int(tail)}}}")
        elif k=="set!":
            need(len(x)==3 and isinstance(x[1],Id),"malformed set!")
            b=self.resolve(x[1],env);need(b is not None and b.kind=="var",f"unbound assignment {x[1]}")
            self.expr(x[2],env);self.emit(rf"\TPset{{{b.value}}}")
        elif k in ("let-syntax","letrec-syntax"):
            need(len(x)>=3 and isinstance(x[1],list),"malformed local syntax")
            child=Env(env)
            for spec in x[1]:
                need(isinstance(spec,list) and len(spec)==2 and isinstance(spec[0],Id),"malformed macro binding")
                need(spec[0] not in child.bindings,"duplicate macro binding")
                child.put(spec[0],Binding("macro",None))
            definition_env=(child if k=="letrec-syntax" else env).snapshot()
            for spec in x[1]:child.bindings[spec[0]].value=Transformer(spec[1],definition_env)
            self.body(x[2:],child,tail)
        elif k=="light-hatch":self.light(x,env)
        elif k in ("hard-hatch","tex:integer","tex:dimension","tex:capture","tex:literal","tex:emit","tex:log"):
            self.hatch(k,x[1:],env)
        elif k:raise CompileError(f"misplaced {k}")
        else:
            for e in x:self.expr(e,env)
            self.emit(rf"\TPcall{{{len(x)-1}}}{{{int(tail)}}}")
    def qq(self,x,d):
        # Introduced helper names resolve at the root, never at the use site.
        m=self.fresh_mark(self.root)
        def h(n): return Id(n,(m,))
        def q(e):return [h("quote"),e]
        if isinstance(x,list) and x:
            if x[0]==S("quasiquote") and len(x)==2:
                return [h("list"),q(x[0]),self.qq(x[1],d+1)]
            if x[0] in (S("unquote"),S("unquote-splicing")) and len(x)==2:
                if d==1:
                    need(x[0]==S("unquote"),"unquote-splicing outside list element")
                    return x[1]
                return [h("list"),q(x[0]),self.qq(x[1],d-1)]
        if isinstance(x,(list,Dotted,Vector)):
            seq=x.head if isinstance(x,Dotted) else x.values if isinstance(x,Vector) else x
            rest=self.qq(x.tail,d) if isinstance(x,Dotted) else q([])
            for e in reversed(seq):
                if d==1 and isinstance(e,list) and len(e)==2 and e[0]==S("unquote-splicing"):
                    rest=[h("append"),e[1],rest]
                else:rest=[h("cons"),self.qq(e,d),rest]
            return [h("list->vector"),rest] if isinstance(x,Vector) else rest
        return q(x)
    def fragment(self,x,env,args,expected=None):
        # Strings are exact scanner fragments; explicit structured wrappers
        # provide safe convenient token construction.
        if x is False:return ""
        if isinstance(x,fractions.Fraction):
            need(x.denominator==1,"scanner number must be integral")
            return str(x.numerator)
        if isinstance(x,Char):return str(x.code)
        if isinstance(x,str):return x
        if isinstance(x,Id):return x.name
        need(isinstance(x,list) and x and isinstance(x[0],Id),"invalid scanner fragment")
        if x[0].name=="seq":
            return "".join(self.fragment(q,env,args,None) for q in x[1:])
        need(len(x)==2,"scanner wrapper needs one operand")
        k=x[0].name;v=x[1]
        if k in ("raw","tokens","group","cs"):
            need(isinstance(v,str),f"{k} requires a literal string")
            if k=="cs":
                need(re.fullmatch(r"[A-Za-z]+|[^A-Za-z\s]",v) is not None,"cs must name one TeX control sequence")
                return "\\"+v+(" " if v.isalpha() else "")
            if k=="group":return "{"+v+"}"
            return v
        if k in ("int","text","native","sp","text-group","native-group"):
            if expected and k=="int":
                need(expected in {"integer","register_index","character_code","output_stream","stream_index","font_family",
                                   "font_parameter","math_code","delimiter_code","expression_int","assignment_rhs","internal_quantity"},
                     f"integer injection incompatible with scanner {expected}")
            args.append(({"text-group":"text","native-group":"native"}.get(k,k),v))
            if k=="native-group": return rf"\TPinjectgroup{{{len(args)}}}"
            injection=rf"\TPinject{{{len(args)}}}"
            return "{"+injection+"}" if k=="text-group" else injection+("sp" if k=="sp" else "")
        raise CompileError(f"unknown scanner fragment {k}")
    def light(self,x,env):
        need(len(x)>=3,"light-hatch expects primitive, form, scanner fragments")
        def name(v):return v.name if isinstance(v,Id) else v
        n,f=name(x[1]),name(x[2]);need(isinstance(n,str) and isinstance(f,str),"primitive and form must be names")
        p,params=self.cat.get(n,f)
        supplied=list(x[3:]); mode="execute";suffix=""
        if supplied and isinstance(supplied[0],list) and supplied[0] and supplied[0][0]==S("result"):
            option=supplied.pop(0);need(len(option)==2,"result expects one mode");mode=name(option[1]);need(mode in ("execute","integer","dimension","tokens"),"invalid hatch result")
        if supplied and isinstance(supplied[-1],list) and supplied[-1] and supplied[-1][0]==S("tail"):
            tail=supplied.pop();need(len(tail)==2 and isinstance(tail[1],str),"tail must be raw literal");suffix=tail[1]
        need(len(supplied)==len(params),f"{n}/{f}: expected {len(params)} scanner arguments (including #f for omitted optional fields)")
        result=p["result"][f]
        if mode=="integer": need(result=="integer" or f=="branch",f"{n}/{f} does not describe an integer result")
        if mode=="dimension": need(result=="dimension",f"{n}/{f} does not describe a dimension result")
        if mode=="tokens": need(f=="expand" or (f=="value" and result in ("integer","dimension","glue","muglue","token_list")),
                                f"{n}/{f} is not a token-producing scanner")
        args=[];parts=[]
        for v,pp in zip(supplied,params):
            need(v is not False or pp.get("optional",False),f"{n}: required scanner parameter {pp['name']}")
            parts.append(self.fragment(v,env,args,pp["type"]))
        # A final explicit tail is required for scanner forms whose continuation
        # is not represented by formal parameters (conditionals, csname, etc.).
        if f=="branch" or n=="csname":need(bool(suffix),f"{n}: provide (tail \"...\") for native continuation/terminator")
        cmd=p["control_sequence"]+(" " if p["kind"]=="control_word" else "")+"".join(parts)+suffix
        if mode=="tokens" and f=="value":cmd=r"\the"+cmd
        self.hatches.append({"primitive":n,"form":f,"result":mode,"semantics":p["semantics"]["press_algebra"].get(f)})
        self.emit_hatch(cmd,mode,args,env)
    def hatch(self,k,args,env):
        need(args,"hatch needs scanner fragments")
        values=[]
        if k=="hard-hatch":
            need(isinstance(args[0],str),"hard-hatch starts with literal raw TeX")
            code="".join(self.fragment(v,env,values) for v in args)
            self.emit_hatch(code,"execute",values,env);return
        if k=="tex:literal":
            need(len(args)==1 and isinstance(args[0],str),"tex:literal requires a literal TeX fragment")
            self.emit_hatch(args[0],"literal",[],env);return
        if k=="tex:emit":
            need(len(args)==1,"tex:emit needs one token-list value")
            self.expr(args[0],env);self.emit(r"\TPemit");return
        if k=="tex:log":
            need(len(args)==1,"tex:log needs one expression")
            self.expr(args[0],env);self.emit(r"\TPlog");return
        code="".join(self.fragment(v,env,values) for v in args)
        mode={"tex:integer":"integer","tex:dimension":"dimension","tex:capture":"tokens"}[k]
        self.emit_hatch(code,mode,values,env)
    def emit_hatch(self,code,mode,args,env):
        for k,v in args:self.expr(v,env)
        setup=rf"\TPprepare{{{len(args)}}}"
        for i,(k,_) in enumerate(args,1):
            setup+=rf"\TPcheckinject{{{i}}}{{{ {'int':1,'sp':1,'text':5,'native':14}[k] }}}"
        # For TeX's expansion, the primitive and native scanner must execute in
        # the generated program; the Python host never evaluates them.
        body=tex_body(code)
        if mode=="execute": wrapped=body+"\n"+r"\relax\TPpush{4}"
        elif mode=="integer":wrapped=r"\TPinteger{"+body+r"}"
        elif mode=="dimension":wrapped=r"\TPdimension{"+body+r"}"
        elif mode=="literal":wrapped=r"\TPliteral{"+body+r"}"
        else:wrapped=r"\TPcapture{"+body+r"}"
        self.emit(setup+"\n"+wrapped)
    def compile(self,forms):
        if self.stdlib:forms=read_scheme(STDLIB)+forms
        self.body(forms,self.root,top=True)
        self.emit(r"\TPpop\TPstop")
        out=["% TeXPresso generated program; requires plain e-TeX.",
             "% Catalogue SHA-256: "+self.cat.digest,
             rf"\ifx\TPloaded\undefined\else\errmessage{{TeXPresso: only one generated module per TeX job}}\fi",r"\gdef\TPloaded{1}",
             "\n".join(self.prelude),RUNTIME,rf"\TPfuel={self.steps}\relax"]
        out.extend(self.init)
        out.append(rf"\global\TPh={len(self.constants)+4}\relax\global\TPconstmax=\TPh\relax")
        for name,(pid,bid) in self.prim_ids.items():
            low,high=PRIMS[name]
            out.append(rf"\TPprimitive{{{pid}}}{{{bid}}}{{{low}}}{{{high}}}")
        out.append(rf"\TPprimitive{{{self.alias[0]}}}{{{self.alias[1]}}}{{1}}{{1}}")
        out.append(PRIMITIVE_CODE)
        for i,op in enumerate(self.code,1):
            out.append(rf"\expandafter\long\expandafter\gdef\csname TPi:{i}\endcsname{{%"+"\n"+op+"%\n}")
        out.extend([r"\global\TPpc=1\relax\TPstep",r"\TPflush"])
        for name,(bid,types,result) in self.exports.items():
            pars="".join(f"#{i}" for i in range(1,len(types)+1))
            converters={"integer":"TPinteger","dimension":"TPdimension","string":"TPnativeString","tokens":"TPliteral"}
            body=rf"\TPexportstart{{{bid}}}{{{self.steps}}}"+ "".join(
                "\\"+converters[t]+"{"+f"#{i}"+"}" for i,t in enumerate(types,1))
            body+=rf"\TPexportinvoke{{{len(types)}}}{{{result}}}"
            out.append(rf"\ifcsname {name}\endcsname\errmessage{{TeXPresso export collision: {name}}}\else")
            out.append(rf"\long\gdef\{name}{pars}{{{body}}}\fi")
        out.extend(self.epilogue)
        if not self.module:out.append(r"\end")
        return "\n".join(out)+"\n"

RUNTIME = r"""
% VM storage: numeric heap addresses, immutable operand/continuation nodes,
% mutable binding cells and aggregate objects. All persistent fields global.
\ifx\numexpr\undefined\errmessage{TeXPresso requires e-TeX}\fi
\countdef\TPpc=32700\relax
\countdef\TPenv=32701\relax
\countdef\TPsp=32702\relax
\countdef\TPk=32703\relax
\countdef\TPh=32704\relax
\countdef\TPfuel=32705\relax
\countdef\TPobj=32706\relax
\countdef\TPvalue=32707\relax
\countdef\TPargs=32708\relax
\countdef\TPnargs=32709\relax
\countdef\TPproc=32710\relax
\countdef\TPtail=32711\relax
\countdef\TPa=32712\relax
\countdef\TPb=32713\relax
\countdef\TPc=32714\relax
\countdef\TPd=32715\relax
\countdef\TPx=32716\relax
\countdef\TPy=32717\relax
\countdef\TPz=32718\relax
\countdef\TPi=32719\relax
\countdef\TPj=32720\relax
\countdef\TPnum=32721\relax
\countdef\TPden=32722\relax
\countdef\TPtmp=32723\relax
\countdef\TPtmpb=32724\relax
\countdef\TPleft=32725\relax
\countdef\TPright=32726\relax
\countdef\TPthird=32727\relax
\countdef\TPresult=32728\relax
\countdef\TPfree=32729\relax
\countdef\TPconstmax=32730\relax
\countdef\TPepoch=32731\relax
\countdef\TPgcwork=32732\relax
\countdef\TPgcid=32733\relax
\countdef\TPgcobj=32734\relax
\countdef\TPgci=32735\relax
\countdef\TPgcj=32736\relax
\countdef\TPgctag=32737\relax
\countdef\TPgctick=32738\relax
\dimendef\TPdim=32700\relax\toksdef\TPnativeScratch=32700\relax
\TPpc=0\relax
\TPenv=0\relax
\TPsp=0\relax
\TPk=0\relax
\TPh=0\relax
\TPfuel=0\relax
\TPobj=0\relax
\TPvalue=0\relax
\TPargs=0\relax
\TPnargs=0\relax
\TPproc=0\relax
\TPtail=0\relax
\TPa=0\relax
\TPb=0\relax
\TPc=0\relax
\TPd=0\relax
\TPx=0\relax
\TPy=0\relax
\TPz=0\relax
\TPi=0\relax
\TPj=0\relax
\TPnum=0\relax
\TPden=0\relax
\TPtmp=0\relax
\TPtmpb=0\relax
\TPleft=0\relax
\TPright=0\relax
\TPthird=0\relax
\TPresult=0\relax
\TPfree=0\relax
\TPconstmax=0\relax
\TPepoch=0\relax
\TPgcwork=0\relax
\TPgcid=0\relax
\TPgcobj=0\relax
\TPgci=0\relax
\TPgcj=0\relax
\TPgctag=0\relax
\TPgctick=0\relax
\long\def\TPerror#1{\errmessage{TeXPresso: #1}\global\TPpc=0\relax}
\def\TPfield#1#2#3{\expandafter\xdef\csname TP#1:#2\endcsname{#3}}
\def\TPf#1#2{\csname TP#1:#2\endcsname}
\def\TPt#1{\TPf{t}{#1}}
\def\TPA#1{\TPf{a}{#1}}
\def\TPB#1{\TPf{b}{#1}}
\def\TPC#1{\TPf{c}{#1}}
\def\TPD#1{\TPf{d}{#1}}
\def\TPE#1{\TPf{e}{#1}}
\def\TPconstant#1#2#3#4{\TPfield{t}{#1}{#2}\TPfield{a}{#1}{#3}\TPfield{b}{#1}{#4}}
\TPconstant{0}{0}{0}{0}
\TPconstant{1}{2}{0}{0}
\TPconstant{2}{2}{1}{0}
\TPconstant{3}{3}{0}{0}
\TPconstant{4}{9}{0}{0}
\def\TPalloc{\ifnum\TPfree=0
 \global\advance\TPh by1\relax\TPobj=\TPh\relax
 \else\TPobj=\TPfree\relax\global\TPfree=\TPf{free}{\the\TPfree}\relax\fi}
\def\TPnew#1{\TPalloc\TPfield{t}{\the\TPobj}{#1}}
\def\TPpush#1{\TPvalue=#1\relax\TPnew{16}
 \TPfield{a}{\the\TPobj}{\the\TPvalue}\TPfield{b}{\the\TPobj}{\the\TPsp}%
 \global\TPsp=\TPobj\relax}
\def\TPpop{\ifnum\TPsp=0 \TPerror{operand stack underflow}\else
 \TPvalue=\TPA{\the\TPsp}\relax\global\TPsp=\TPB{\the\TPsp}\relax\fi}
\def\TPjump#1{\global\TPpc=#1\relax}
\def\TPbranch#1{\TPpop\ifnum\TPvalue=1 \TPjump{#1}\fi}
\def\TPstop{\global\TPpc=0\relax}
\def\TPstep{\ifnum\TPpc=0 \else\expandafter\TPdispatch\fi}
% Dispatch must close conditional frames before the next iteration.
\def\TPdispatch{\ifnum\TPfuel<1 \expandafter\TPexhaust\else\expandafter\TPrunone\fi}
\def\TPexhaust{\TPerror{execution budget exhausted}}
\def\TPrunone{\global\advance\TPfuel by-1\relax
 \edef\TPinstruction{\noexpand\csname TPi:\the\TPpc\noexpand\endcsname}%
 \global\advance\TPpc by1\relax\TPinstruction\TPgcmaybe\TPstep}
\def\TPdeclare#1{\ifcsname TPbind:\the\TPenv:#1\endcsname\else
 \TPnew{18}\TPfield{a}{\the\TPobj}{0}\TPfield{b}{\the\TPobj}{\TPB{\the\TPenv}}%
 \TPfield{c}{\the\TPobj}{#1}\TPfield{b}{\the\TPenv}{\the\TPobj}%
 \TPfield{bind}{\the\TPenv:#1}{\the\TPobj}\fi}
\def\TPfind#1{\TPtmp=\TPenv\relax\TPfindloop{#1}}
\def\TPfindloop#1{\ifcsname TPbind:\the\TPtmp:#1\endcsname
 \let\TPnext\relax\else
 \ifnum\TPtmp=0 \TPerror{unbound runtime variable #1}\let\TPnext\relax
 \else\TPtmp=\TPA{\the\TPtmp}\relax\def\TPnext{\TPfindloop{#1}}\fi
 \fi\TPnext}
\def\TPload#1{\TPfind{#1}\TPvalue=\TPA{\TPf{bind}{\the\TPtmp:#1}}\relax
 \ifnum\TPvalue=0 \TPerror{uninitialized recursive binding #1}\fi\TPpush{\TPvalue}}
\def\TPset#1{\TPpop\TPfind{#1}\TPfield{a}{\TPf{bind}{\the\TPtmp:#1}}{\the\TPvalue}\TPpush{4}}
\def\TPexpect#1#2{\ifnum\TPt{#1}=#2\relax\else\TPerror{wrong value type (expected #2)}\fi}
\def\TPintcheck#1{\TPexpect{#1}{1}\ifnum\TPB{#1}=1\relax\else\TPerror{expected exact integer}\fi}
\def\TPclosure#1{\TPnew{7}\TPfield{a}{\the\TPobj}{#1}\TPfield{b}{\the\TPobj}{\the\TPenv}\TPpush{\TPobj}}
\def\TPframe#1{\TPnew{19}\TPfield{a}{\the\TPobj}{\the\TPpc}%
 \TPfield{b}{\the\TPobj}{\the\TPenv}\TPfield{c}{\the\TPobj}{\the\TPsp}%
 \TPfield{d}{\the\TPobj}{\the\TPk}\TPfield{e}{\the\TPobj}{#1}\global\TPk=\TPobj\relax}
\def\TPreturn{\TPpop\TPresult=\TPvalue\relax
 \ifnum\TPk=0 \TPerror{return without continuation}\else
 \TPleft=\TPE{\the\TPk}\relax
 \ifnum\TPleft=0 \else\TPright=\TPf{consumer}{\the\TPk}\relax
  \TPthird=\TPf{tail}{\the\TPk}\relax\fi
 \global\TPpc=\TPA{\the\TPk}\relax\global\TPenv=\TPB{\the\TPk}\relax
 \global\TPsp=\TPC{\the\TPk}\relax\global\TPk=\TPD{\the\TPk}\relax
 \ifnum\TPleft=0 \TPpush{\TPresult}\let\TPnext\relax
 \else\let\TPnext\TPconsumer\fi\TPnext\fi}
\def\TPcall#1#2{\TPargs=3\relax\TPnargs=#1\relax\TPi=#1\relax\TPtail=#2\relax
 \TPcollect\TPpop\TPproc=\TPvalue\relax\TPinvoke}
\def\TPcollect{\ifnum\TPi>0 \TPpop\TPnew{4}%
 \TPfield{a}{\the\TPobj}{\the\TPvalue}\TPfield{b}{\the\TPobj}{\the\TPargs}%
 \TPargs=\TPobj\relax\advance\TPi by-1\relax\expandafter\TPcollect\fi}
\def\TPinvoke{\ifcase\TPt{\the\TPproc}\relax\let\TPnext\TPbadproc
 \or\let\TPnext\TPbadproc\or\let\TPnext\TPbadproc\or\let\TPnext\TPbadproc
 \or\let\TPnext\TPbadproc\or\let\TPnext\TPbadproc\or\let\TPnext\TPbadproc
 \or\let\TPnext\TPenter\or\let\TPnext\TPbuiltin
 \or\let\TPnext\TPbadproc\or\let\TPnext\TPbadproc\or\let\TPnext\TPbadproc
 \or\let\TPnext\TPresume\else\let\TPnext\TPbadproc\fi\TPnext}
\def\TPbadproc{\TPerror{application of a nonprocedure}}
\def\TPenter{\ifnum\TPtail=0 \TPframe{0}\fi
 \TPnew{17}\TPfield{b}{\the\TPobj}{0}\TPfield{a}{\the\TPobj}{\TPB{\the\TPproc}}\global\TPenv=\TPobj\relax
 \global\TPpc=\TPA{\the\TPproc}\relax}
\def\TParity#1#2{\ifnum\TPnargs<#1 \TPerror{too few arguments}\fi
 \ifnum#2<0 \else\ifnum\TPnargs>#2 \TPerror{too many arguments}\fi\fi}
\def\TPbindarg#1{\TPdeclare{#1}\TPfield{a}{\TPf{bind}{\the\TPenv:#1}}{\TPA{\the\TPargs}}\TPargs=\TPB{\the\TPargs}\relax}
\def\TPbindrest#1{\TPdeclare{#1}\TPfield{a}{\TPf{bind}{\the\TPenv:#1}}{\the\TPargs}}
\def\TPprimitive#1#2#3#4{\TPnew{8}\TPfield{a}{\the\TPobj}{#1}%
 \TPfield{lo}{#1}{#3}\TPfield{hi}{#1}{#4}\TPvalue=\TPobj\relax\TPdeclare{#2}\TPfield{a}{\TPf{bind}{0:#2}}{\the\TPvalue}}
\def\TPbuiltin{\TParity{\TPf{lo}{\TPA{\the\TPproc}}}{\TPf{hi}{\TPA{\the\TPproc}}}%
 \csname TPprim:\TPA{\the\TPproc}\endcsname}
\def\TPone{\TPleft=\TPA{\the\TPargs}\relax}
\def\TPtwo{\TPone\TPright=\TPA{\TPB{\the\TPargs}}\relax}
\def\TPthree{\TPtwo\TPthird=\TPA{\TPB{\TPB{\the\TPargs}}}\relax}
\def\TPtake{\TPleft=\TPA{\the\TPargs}\relax\TPargs=\TPB{\the\TPargs}\relax}
\def\TPbool#1{\ifnum#1\relax\TPpush{2}\else\TPpush{1}\fi}
\def\TPtagpred#1{\TPone\TPbool{\TPt{\the\TPleft}=#1}}
\def\TPpair{\TPnew{4}\TPfield{a}{\the\TPobj}{\the\TPleft}\TPfield{b}{\the\TPobj}{\the\TPright}\TPpush{\TPobj}}
\def\TPcar{\TPone\TPexpect{\the\TPleft}{4}\TPpush{\TPA{\the\TPleft}}}
\def\TPcdr{\TPone\TPexpect{\the\TPleft}{4}\TPpush{\TPB{\the\TPleft}}}
\def\TPmutpair#1{\TPtwo\TPexpect{\the\TPleft}{4}\TPfield{#1}{\the\TPleft}{\the\TPright}\TPpush{4}}
% Exact bounded rational arithmetic. TeX itself checks arithmetic overflow.
\def\TPnormalize{\ifnum\TPden=0 \TPerror{division by zero}\TPden=1\relax\fi
 \ifnum\TPden<0 \multiply\TPden by-1\multiply\TPnum by-1\fi
 \TPx=\TPnum\relax\ifnum\TPx<0 \multiply\TPx by-1\fi
 \TPy=\TPden\relax\TPgcd
 \ifnum\TPx>1 \divide\TPnum by\TPx\divide\TPden by\TPx\fi}
\def\TPgcd{\ifnum\TPy=0 \else
 \TPz=\TPx\relax\divide\TPz by\TPy\multiply\TPz by\TPy
 \advance\TPx by-\TPz\relax\TPz=\TPx\relax\TPx=\TPy\relax\TPy=\TPz\relax
 \expandafter\TPgcd\fi}
\def\TPnumvalue{\TPnormalize\TPnew{1}\TPfield{a}{\the\TPobj}{\the\TPnum}\TPfield{b}{\the\TPobj}{\the\TPden}\TPpush{\TPobj}}
\def\TPnumber#1{\TPnum=#1\relax\TPden=1\relax\TPnumvalue}
\def\TPinteger#1{\TPnumber{#1}}
\def\TPdimension#1{\TPdim=#1\relax\TPnumber{\number\TPdim}}
\def\TPreadnum{\TPexpect{\the\TPleft}{1}\TPa=\TPA{\the\TPleft}\relax\TPb=\TPB{\the\TPleft}\relax}
\def\TPplus{\TPnum=0\relax\TPden=1\relax\let\TPmathop\TPaddstep\TPmathloop\TPnumvalue}
\def\TPtimes{\TPnum=1\relax\TPden=1\relax\let\TPmathop\TPmulstep\TPmathloop\TPnumvalue}
\def\TPminus{\TPtake\TPreadnum\TPnum=\TPa\relax\TPden=\TPb\relax
 \ifnum\TPargs=3 \multiply\TPnum by-1\else\let\TPmathop\TPsubstep\TPmathloop\fi\TPnumvalue}
\def\TPdivide{\TPtake\TPreadnum\TPnum=\TPa\relax\TPden=\TPb\relax
 \ifnum\TPargs=3 \TPnum=\TPb\relax\TPden=\TPa\relax
 \else\let\TPmathop\TPdivstep\TPmathloop\fi\TPnumvalue}
\def\TPmathloop{\ifnum\TPargs=3 \else
 \TPtake\TPreadnum\TPmathop\TPnormalize\expandafter\TPmathloop\fi}
\def\TPaddstep{\multiply\TPnum by\TPb\multiply\TPa by\TPden
 \advance\TPnum by\TPa\multiply\TPden by\TPb}
\def\TPsubstep{\multiply\TPa by-1\TPaddstep}
\def\TPmulstep{\multiply\TPnum by\TPa\multiply\TPden by\TPb}
\def\TPdivstep{\multiply\TPnum by\TPb\multiply\TPden by\TPa}
\def\TPcompare#1{\TPtake\TPreadnum\TPnum=\TPa\relax\TPden=\TPb\relax
 \TPresult=2\relax\def\TPcmpop{#1}\TPcmploop\TPpush{\TPresult}}
\def\TPcmploop{\ifnum\TPargs=3 \else
 \TPtake\TPreadnum\TPx=\numexpr\TPnum*\TPb\relax\TPy=\numexpr\TPa*\TPden\relax
 \csname TPcmp:\TPcmpop\endcsname
 \TPnum=\TPa\relax\TPden=\TPb\relax\expandafter\TPcmploop\fi}
\expandafter\def\csname TPcmp:eq\endcsname{\ifnum\TPx=\TPy\else\TPresult=1\fi}
\expandafter\def\csname TPcmp:lt\endcsname{\ifnum\TPx<\TPy\else\TPresult=1\fi}
\expandafter\def\csname TPcmp:gt\endcsname{\ifnum\TPx>\TPy\else\TPresult=1\fi}
\expandafter\def\csname TPcmp:le\endcsname{\ifnum\TPx>\TPy\TPresult=1\fi}
\expandafter\def\csname TPcmp:ge\endcsname{\ifnum\TPx<\TPy\TPresult=1\fi}
\def\TPintbinary{\TPtwo\TPintcheck{\the\TPleft}\TPintcheck{\the\TPright}%
 \TPa=\TPA{\the\TPleft}\relax\TPb=\TPA{\the\TPright}\relax}
\def\TPquotrem#1{\TPintbinary\ifnum\TPb=0 \TPerror{division by zero}\TPb=1\relax\fi
 \TPc=\TPa\relax\divide\TPc by\TPb
 \ifcase#1\relax\TPnumber{\TPc}\or
 \multiply\TPc by\TPb\advance\TPa by-\TPc\TPnumber{\TPa}\or
 \multiply\TPc by\TPb\advance\TPa by-\TPc
 \ifnum\TPa=0 \else\ifnum\TPb<0 \ifnum\TPa>0 \advance\TPa by\TPb\fi
 \else\ifnum\TPa<0 \advance\TPa by\TPb\fi\fi\fi\TPnumber{\TPa}\fi}
\def\TPintegerpred{\TPone\ifnum\TPt{\the\TPleft}=1
 \TPbool{\TPB{\the\TPleft}=1}\else\TPpush{1}\fi}
\def\TPprocpred{\TPone\TPa=\TPt{\the\TPleft}\relax
 \ifnum\TPa=7 \TPpush{2}\else\ifnum\TPa=8 \TPpush{2}\else\TPbool{\TPa=12}\fi\fi}
\def\TPeqv{\TPtwo\TPresult=1\relax
 \ifnum\TPleft=\TPright \TPresult=2\relax\else
 \ifnum\TPt{\the\TPleft}=\TPt{\the\TPright}\relax
 \ifnum\TPt{\the\TPleft}=1
 \ifnum\TPA{\the\TPleft}=\TPA{\the\TPright}\relax
 \ifnum\TPB{\the\TPleft}=\TPB{\the\TPright}\relax\TPresult=2\relax\fi\fi
 \else\ifnum\TPt{\the\TPleft}=10
 \ifnum\TPA{\the\TPleft}=\TPA{\the\TPright}\relax\TPresult=2\relax\fi\fi\fi\fi\fi
 \TPpush{\TPresult}}
% Continuations preserve all trampoline state except mutable Scheme store.
\def\TPcallcc{\TPone\TPproc=\TPleft\relax\TPnew{12}
 \TPfield{a}{\the\TPobj}{\the\TPpc}\TPfield{b}{\the\TPobj}{\the\TPenv}
 \TPfield{c}{\the\TPobj}{\the\TPsp}\TPfield{d}{\the\TPobj}{\the\TPk}
 \TPleft=\TPobj\relax\TPnew{4}\TPfield{a}{\the\TPobj}{\the\TPleft}\TPfield{b}{\the\TPobj}{3}
 \TPargs=\TPobj\relax\TPnargs=1\relax\TPinvoke}
\def\TPresume{\ifnum\TPnargs=1 \TPone\else
 \TPnew{15}\TPfield{a}{\the\TPobj}{\the\TPargs}\TPleft=\TPobj\relax\fi
 \global\TPpc=\TPA{\the\TPproc}\relax\global\TPenv=\TPB{\the\TPproc}\relax
 \global\TPsp=\TPC{\the\TPproc}\relax\global\TPk=\TPD{\the\TPproc}\relax\TPpush{\TPleft}}
\def\TPapply{\TPtake\TPproc=\TPleft\relax\TPresult=3\relax\TPi=\TPnargs\relax
 \advance\TPi by-2\relax\TPapplyprefix
 \TPtake\TPargs=\TPleft\relax\TPnargs=0\relax\TPcountargs
 \TPcombineprefix\TPinvoke}
\def\TPapplyprefix{\ifnum\TPi>0 \TPtake\TPnew{4}%
 \TPfield{a}{\the\TPobj}{\the\TPleft}\TPfield{b}{\the\TPobj}{\the\TPresult}%
 \TPresult=\TPobj\relax\advance\TPi by-1\relax\expandafter\TPapplyprefix\fi}
\def\TPcountargs{\TPj=\TPargs\relax\TPcountloop}
\def\TPcountloop{\ifnum\TPj=3 \else\TPexpect{\the\TPj}{4}%
 \ifnum\TPnargs>100000 \TPerror{cyclic or oversized argument list}\else
 \advance\TPnargs by1\relax\TPj=\TPB{\the\TPj}\relax\expandafter\expandafter\expandafter\TPcountloop\fi\fi}
\def\TPcombineprefix{\ifnum\TPresult=3 \else
 \TPnew{4}\TPfield{a}{\the\TPobj}{\TPA{\the\TPresult}}\TPfield{b}{\the\TPobj}{\the\TPargs}%
 \TPargs=\TPobj\relax\TPresult=\TPB{\the\TPresult}\relax\advance\TPnargs by1\relax
 \expandafter\TPcombineprefix\fi}
\def\TPvalues{\ifnum\TPnargs=1 \TPone\TPpush{\TPleft}\else
 \TPnew{15}\TPfield{a}{\the\TPobj}{\the\TPargs}\TPpush{\TPobj}\fi}
\def\TPcallvalues{\TPtwo\TPproc=\TPleft\relax\TPframe{1}%
 \TPfield{consumer}{\the\TPk}{\the\TPright}\TPfield{tail}{\the\TPk}{\the\TPtail}
 \global\TPpc=-1\relax\TPargs=3\relax\TPnargs=0\relax\TPtail=1\relax\TPinvoke}
\expandafter\def\csname TPi:-1\endcsname{\TPreturn}
\def\TPconsumer{\TPproc=\TPright\relax\TPtail=\TPthird\relax
 \ifnum\TPt{\the\TPresult}=15 \TPargs=\TPA{\the\TPresult}\relax\TPnargs=0\relax\TPcountargs
 \else\TPnew{4}\TPfield{a}{\the\TPobj}{\the\TPresult}\TPfield{b}{\the\TPobj}{3}
 \TPargs=\TPobj\relax\TPnargs=1\relax\fi\TPinvoke}
% Indexed objects: string, symbol and vector share length/index storage.
\def\TPchecklength{\ifnum\TPa<0 \TPerror{negative aggregate length}\fi
 \ifnum\TPa>100000 \TPerror{aggregate length exceeds limit}\fi}
\def\TPmakeindexed#1{\TPone\TPintcheck{\the\TPleft}\TPa=\TPA{\the\TPleft}\relax\TPchecklength
 \ifnum\TPnargs=2 \TPtwo\else\TPright=4\relax\fi
 \ifnum#1=5 \ifnum\TPnargs=2 \TPexpect{\the\TPright}{10}\TPright=\TPA{\the\TPright}\relax
 \else\TPright=32\relax\fi\fi
 \TPnew{#1}\TPfield{a}{\the\TPobj}{\the\TPa}\TPi=0\relax\TPfillindex\TPpush{\TPobj}}
\def\TPfillindex{\ifnum\TPi<\TPa \TPfield{v}{\the\TPobj:\the\TPi}{\the\TPright}%
 \advance\TPi by1\relax\expandafter\TPfillindex\fi}
\def\TPindexed#1{\TPnew{#1}\TPfield{a}{\the\TPobj}{\the\TPnargs}\TPi=0\relax
 \def\TPitype{#1}\TPindexedloop\TPpush{\TPobj}}
\def\TPindexedloop{\ifnum\TPargs=3 \else\TPtake
 \ifnum\TPitype=5 \TPexpect{\the\TPleft}{10}\TPleft=\TPA{\the\TPleft}\relax\fi
 \TPfield{v}{\the\TPobj:\the\TPi}{\the\TPleft}\advance\TPi by1\relax\expandafter\TPindexedloop\fi}
\def\TPlength#1{\TPone\TPexpect{\the\TPleft}{#1}\TPnumber{\TPA{\the\TPleft}}}
\def\TPindexcheck#1{\TPexpect{\the\TPleft}{#1}\TPintcheck{\the\TPright}
 \TPi=\TPA{\the\TPright}\relax
 \ifnum\TPi<0 \TPerror{negative index}\fi
 \ifnum\TPi<\TPA{\the\TPleft}\relax\else\TPerror{index out of range}\fi}
\def\TPref#1{\TPtwo\TPindexcheck{#1}\TPa=\TPf{v}{\the\TPleft:\the\TPi}\relax
 \ifnum#1=5 \TPnew{10}\TPfield{a}{\the\TPobj}{\the\TPa}\TPpush{\TPobj}\else\TPpush{\TPa}\fi}
\def\TPsetindex#1{\TPthree\TPindexcheck{#1}%
 \ifnum#1=5 \TPexpect{\the\TPthird}{10}\TPthird=\TPA{\the\TPthird}\relax\fi
 \TPfield{v}{\the\TPleft:\the\TPi}{\the\TPthird}\TPpush{4}}
\def\TPcharcode{\TPone\TPexpect{\the\TPleft}{10}\TPnumber{\TPA{\the\TPleft}}}
\def\TPcharfromnum{\TPone\TPintcheck{\the\TPleft}\TPa=\TPA{\the\TPleft}\relax
 \ifnum\TPa<1 \TPerror{character outside ASCII}\fi\ifnum\TPa>127 \TPerror{character outside ASCII}\fi
 \TPnew{10}\TPfield{a}{\the\TPobj}{\the\TPa}\TPpush{\TPobj}}
\def\TPcharcmp#1{\TPtwo\TPexpect{\the\TPleft}{10}\TPexpect{\the\TPright}{10}%
 \TPbool{\TPA{\the\TPleft}#1\TPA{\the\TPright}}}
\def\TPcopyindexed#1{\TPnew{#1}\TPa=\TPA{\the\TPleft}\relax\TPfield{a}{\the\TPobj}{\the\TPa}%
 \TPi=0\relax\TPcopyloop}
\def\TPcopyloop{\ifnum\TPi<\TPa
 \TPfield{v}{\the\TPobj:\the\TPi}{\TPf{v}{\the\TPleft:\the\TPi}}%
 \advance\TPi by1\relax\expandafter\TPcopyloop\fi}
\def\TPsymbolstring{\TPone\TPexpect{\the\TPleft}{6}\TPcopyindexed{5}\TPpush{\TPobj}}
\def\TPintern#1{\TPfield{symbol}{\TPtext{#1}}{#1}}
\def\TPstringsymbol{\TPone\TPexpect{\the\TPleft}{5}
 \ifcsname TPsymbol:\TPtext{\the\TPleft}\endcsname
 \TPpush{\TPf{symbol}{\TPtext{\the\TPleft}}}\else
 \TPcopyindexed{6}\TPintern{\the\TPobj}\TPpush{\TPobj}\fi}
\def\TPstringeq{\TPtwo\TPexpect{\the\TPleft}{5}\TPexpect{\the\TPright}{5}%
 \edef\TPsa{\TPtext{\the\TPleft}}\edef\TPsb{\TPtext{\the\TPright}}%
 \ifx\TPsa\TPsb\TPpush{2}\else\TPpush{1}\fi}
% Build safely catcoded printable text; TeX syntax characters in Scheme strings
% never acquire executable meaning through string representation.
\TPi=1\relax
\def\TPmakechars{\begingroup\lccode`\?=\TPi\relax
 \lowercase{\endgroup\def\TPcharvalue{?}}%
 \TPfield{char}{\the\TPi}{\TPcharvalue}%
 \advance\TPi by1\relax\ifnum\TPi<128 \expandafter\TPmakechars\fi}
\TPmakechars
\def\TPch#1{\TPf{char}{#1}}
\def\TPtext#1{\TPtextloop{#1}{0}}
\def\TPtextloop#1#2{\ifnum#2<\TPA{#1} 
 \TPch{\TPf{v}{#1:#2}}\expandafter\TPtextloopnext
 \else\expandafter\TPtextloopend\fi{#1}{#2}}
\def\TPtextloopnext#1#2{\TPtextloop{#1}{\number\numexpr#2+1\relax}}
\def\TPtextloopend#1#2{}
\def\TPcapture#1{\edef\TPcaptured{#1}\TPnew{14}%
 \expandafter\global\expandafter\let\csname TPa:\the\TPobj\endcsname\TPcaptured\TPpush{\TPobj}}
\long\def\TPliteral#1{\TPnativeScratch={#1}\TPnew{14}%
 \expandafter\xdef\csname TPa:\the\TPobj\endcsname{\the\TPnativeScratch}\TPpush{\TPobj}}
\def\TPinjectgroup#1{\expandafter\TPinjectgroupaux\csname TPa:\TPf{inject}{#1}\endcsname}
\def\TPinjectgroupaux#1{\expandafter{#1}}
\def\TPemit{\TPpop\TPexpect{\the\TPvalue}{14}\TPA{\the\TPvalue}\relax\TPpush{4}}
\def\TPprepare#1{\TPi=#1\relax\TPprepareloop}
\def\TPprepareloop{\ifnum\TPi>0 \TPpop\TPfield{inject}{\the\TPi}{\the\TPvalue}%
 \advance\TPi by-1\relax\expandafter\TPprepareloop\fi}
\def\TPcheckinject#1#2{\ifnum#2=1 \TPintcheck{\TPf{inject}{#1}}\else\TPexpect{\TPf{inject}{#1}}{#2}\fi}
\def\TPinject#1{\ifcase\TPt{\TPf{inject}{#1}} \or\TPA{\TPf{inject}{#1}}%
 \or\or\or\or\TPtext{\TPf{inject}{#1}}\or\or\or\or\or\or\or\or\or\TPA{\TPf{inject}{#1}}\fi}
% Display and write accumulate output until newline/final exit.
\def\TPoutput{}
\def\TPflush{\ifx\TPoutput\empty\else\immediate\write16{\TPoutput}\gdef\TPoutput{}\fi}
\def\TPnewline{\immediate\write16{\TPoutput}\gdef\TPoutput{}\TPpush{4}}
\def\TPdisplay#1{\TPone\xdef\TPoutput{\TPoutput\TPrender{\the\TPleft}{#1}{0}}\TPpush{4}}
\def\TPlog{\TPpop\immediate\write16{\TPrender{\the\TPvalue}{0}{0}}\TPpush{4}}
\def\TPdetok#1{\expandafter\detokenize\expandafter{#1}}
\def\TPrender#1#2#3{\ifnum#3>128 \TPch{35}<depth-limit>\else
 \ifcase\TPt{#1} \TPch{35}<uninitialized>%
 \or\TPA{#1}\ifnum\TPB{#1}=1 \else/\TPB{#1}\fi
 \or\TPch{35}\ifnum\TPA{#1}=0 f\else t\fi
 \or()%
 \or(\TPpairrender{#1}{#2}{\number\numexpr#3+1\relax})%
 \or\ifnum#2=1 \TPch{34}\TPquotedloop{#1}{0}\TPch{34}\else\TPtext{#1}\fi
 \or\TPtext{#1}%
 \or\TPch{35}<procedure>%
 \or\TPch{35}<primitive>%
 \or\TPch{35}<unspecified>%
 \or\ifnum#2=1 \TPch{35}\TPch{92}\ifnum\TPA{#1}=32 space\else\ifnum\TPA{#1}=10 newline\else\TPch{\TPA{#1}}\fi\fi
 \else\TPch{\TPA{#1}}\fi
 \or\TPch{35}(\TPvectorrender{#1}{#2}{#3}{0})%
 \or\TPch{35}<continuation>\or\TPch{35}<unused>%
 \or\expandafter\TPdetok\csname TPa:#1\endcsname
 \or\TPch{35}<multiple-values>\fi\fi}
\def\TPpairrender#1#2#3{\ifnum#3>128 \TPch{35}<depth-limit>\else
 \TPrender{\TPA{#1}}{#2}{#3}%
 \ifnum\TPB{#1}=3 \else
 \ifnum\TPt{\TPB{#1}}=4 \TPch{32}\TPpairrender{\TPB{#1}}{#2}{\number\numexpr#3+1\relax}%
 \else\TPch{32}.\TPch{32}\TPrender{\TPB{#1}}{#2}{\number\numexpr#3+1\relax}\fi\fi\fi}
\def\TPvectorrender#1#2#3#4{\ifnum#4<\TPA{#1} 
 \ifnum#4>0 \TPch{32}\fi
 \TPrender{\TPf{v}{#1:#4}}{#2}{\number\numexpr#3+1\relax}%
 \TPvectorrender{#1}{#2}{#3}{\number\numexpr#4+1\relax}\fi}
\def\TPquotedloop#1#2{\ifnum#2<\TPA{#1} 
 \ifnum\TPf{v}{#1:#2}=34 \TPch{92}\fi
 \ifnum\TPf{v}{#1:#2}=92 \TPch{92}\fi
 \TPch{\TPf{v}{#1:#2}}\TPquotedloop{#1}{\number\numexpr#2+1\relax}\fi}
\def\TPerrorvalue{\TPone\TPerror{\TPrender{\the\TPleft}{0}{0}}}
\def\TPtokstring{\TPone\TPexpect{\the\TPleft}{14}%
 \edef\TPsa{\expandafter\TPdetok\csname TPa:\the\TPleft\endcsname}\TPmakestring}
\def\TPrenderstring{\TPtwo\edef\TPsa{\TPrender{\the\TPleft}{\ifnum\TPright=1 0\else 1\fi}{0}}\TPmakestring}
\def\TPmakestring{\TPnew{5}\TPi=0\relax\expandafter\TPstartwords\expandafter{\TPsa}
 \TPfield{a}{\the\TPobj}{\the\TPi}\TPpush{\TPobj}}
% The detokenized representation can contain catcode-10 spaces; normalize
% through the expandable \detokenize representation's explicit space handling.
\def\TPstartwords#1{\TPtokwords#1 \TPendwords}
\def\TPtokwords#1 #2\TPendwords{\TPtokloop#1\TPsentinel
 \def\TPwordrest{#2}\ifx\TPwordrest\empty\let\TPnext\relax\else
 \TPfield{v}{\the\TPobj:\the\TPi}{32}\advance\TPi by1\relax
 \def\TPnext{\TPtokwords#2\TPendwords}\fi\TPnext}
\def\TPtokloop#1{\ifx#1\TPsentinel\let\TPnext\relax\else
 \TPfield{v}{\the\TPobj:\the\TPi}{\number`#1}\advance\TPi by1\relax
 \let\TPnext\TPtokloop\fi\TPnext}

% Native TeX embedding, nonexpandable entry points with typed TeX arguments.
\def\TPnativeString#1{\edef\TPsa{\detokenize{#1}}\TPmakestring}
\def\TPexportstart#1#2{\ifnum\TPpc=0\relax\else\TPerror{reentrant native export}\fi
 \global\TPfuel=#2\relax\global\TPenv=0\relax\global\TPsp=0\relax\global\TPk=0\relax
 \TPload{#1}}
\def\TPexportinvoke#1#2{\global\TPpc=-2\relax\TPcall{#1}{0}\TPstep
 \csname TPexportresult:#2\endcsname\TPflush}
\expandafter\def\csname TPi:-2\endcsname{\TPpop\global\TPexportvalue=\TPvalue\relax\TPstop}
\countdef\TPexportvalue=32760\relax\global\TPexportvalue=0\relax
\def\TeXPressoResult{}
\expandafter\def\csname TPexportresult:integer\endcsname{
 \TPintcheck{\the\TPexportvalue}\xdef\TeXPressoResult{\TPA{\the\TPexportvalue}}}
\expandafter\def\csname TPexportresult:dimension\endcsname{
 \TPintcheck{\the\TPexportvalue}\xdef\TeXPressoResult{\TPA{\the\TPexportvalue}sp}}
\expandafter\def\csname TPexportresult:boolean\endcsname{
 \TPexpect{\the\TPexportvalue}{2}\xdef\TeXPressoResult{\TPA{\the\TPexportvalue}}}
\expandafter\def\csname TPexportresult:string\endcsname{
 \TPexpect{\the\TPexportvalue}{5}\xdef\TeXPressoResult{\TPtext{\the\TPexportvalue}}}
\expandafter\def\csname TPexportresult:tokens\endcsname{
 \TPexpect{\the\TPexportvalue}{14}%
 \expandafter\global\expandafter\let\expandafter\TeXPressoResult\csname TPa:\the\TPexportvalue\endcsname}
\expandafter\def\csname TPexportresult:value\endcsname{
 \xdef\TeXPressoResult{\TPrender{\the\TPexportvalue}{1}{0}}}
\expandafter\def\csname TPexportresult:void\endcsname{\gdef\TeXPressoResult{}}

% Mark/sweep at instruction boundaries. The free list reuses object IDs so
% long tail-recursive programs do not retain dead frames/operand nodes.
\def\TPgcmaybe{\global\advance\TPgctick by1\relax
 \ifnum\TPgctick>2047 \global\TPgctick=0\relax\TPgc\fi}
\def\TPmark#1{\TPgcid=#1\relax\ifnum\TPgcid>0
 \ifnum\TPgcid>\TPh\else
 \ifnum\TPt{\the\TPgcid}=0\relax\else
 \ifcsname TPmark:\the\TPgcid\endcsname
 \ifnum\TPf{mark}{\the\TPgcid}=\TPepoch\relax\let\TPgcaction\relax
 \else\let\TPgcaction\TPmarknew\fi
 \else\let\TPgcaction\TPmarknew\fi\TPgcaction\fi\fi\fi}
\def\TPmarknew{\TPfield{mark}{\the\TPgcid}{\the\TPepoch}%
 \TPfield{gcn}{\the\TPgcid}{\the\TPgcwork}\TPgcwork=\TPgcid\relax}
\def\TPgc{\global\advance\TPepoch by1\relax\TPgcwork=0\relax
 \TPmark{\TPexportvalue}\TPmark{\TPB{0}}\TPmark{\TPenv}\TPmark{\TPsp}\TPmark{\TPk}\TPmark{\TPargs}\TPmark{\TPproc}%
 \TPgci=1\relax\TPgcroots\TPgcscan\TPgci=5\relax\TPgcsweep}
\def\TPgcroots{\ifnum\TPgci>\TPh\else
 \ifnum\TPgci>\TPconstmax\relax
 \ifnum\TPt{\the\TPgci}=6 \TPmark{\TPgci}\fi
 \else\TPmark{\TPgci}\fi
 \advance\TPgci by1\relax\expandafter\TPgcroots\fi}
\def\TPgcscan{\ifnum\TPgcwork=0\else
 \TPgcobj=\TPgcwork\relax\TPgcwork=\TPf{gcn}{\the\TPgcobj}\relax
 \TPgctag=\TPt{\the\TPgcobj}\relax
 \ifcase\TPgctag
 \or\or\or\or\TPgcab
 \or\or\or\TPmark{\TPB{\the\TPgcobj}}%
 \or\or\or\or\TPgcj=0\relax\TPgcvector
 \or\TPgcbcd\or\or\or\TPmark{\TPA{\the\TPgcobj}}%
 \or\TPgcab\or\TPgcab\or\TPgcab\or\TPgcbcd
 \ifnum\TPE{\the\TPgcobj}=1 \TPmark{\TPf{consumer}{\the\TPgcobj}}\fi
 \fi\expandafter\TPgcscan\fi}
\def\TPgcab{\TPmark{\TPA{\the\TPgcobj}}\TPmark{\TPB{\the\TPgcobj}}}
\def\TPgcbcd{\TPmark{\TPB{\the\TPgcobj}}\TPmark{\TPC{\the\TPgcobj}}\TPmark{\TPD{\the\TPgcobj}}}
\def\TPgcvector{\ifnum\TPgcj<\TPA{\the\TPgcobj}\relax
 \TPmark{\TPf{v}{\the\TPgcobj:\the\TPgcj}}\advance\TPgcj by1\relax
 \expandafter\TPgcvector\fi}
\def\TPgcsweep{\ifnum\TPgci>\TPh\else
 \ifnum\TPt{\the\TPgci}=0\relax\else
 \ifcsname TPmark:\the\TPgci\endcsname
 \ifnum\TPf{mark}{\the\TPgci}=\TPepoch\relax\let\TPgcaction\relax
 \else\let\TPgcaction\TPgcreclaim\fi
 \else\let\TPgcaction\TPgcreclaim\fi\TPgcaction\fi
 \advance\TPgci by1\relax\expandafter\TPgcsweep\fi}
\def\TPgcreclaim{\ifnum\TPt{\the\TPgci}=17
 \TPgcj=\TPB{\the\TPgci}\relax\TPgcunbind\fi
 \TPfield{t}{\the\TPgci}{0}\TPfield{free}{\the\TPgci}{\the\TPfree}%
 \global\TPfree=\TPgci\relax}
\def\TPgcunbind{\ifnum\TPgcj=0\else
 \expandafter\global\expandafter\let\csname TPbind:\the\TPgci:\TPC{\the\TPgcj}\endcsname\undefined
 \TPgcj=\TPB{\the\TPgcj}\relax\expandafter\TPgcunbind\fi}

"""
# Native Scheme primitive dispatch. Functions referenced here are implemented
# entirely in the generated TeX runtime above.
PRIMITIVE_BODIES = {
    "+":r"\TPplus","-":r"\TPminus","*":r"\TPtimes","/":r"\TPdivide",
    "=":r"\TPcompare{eq}","<":r"\TPcompare{lt}",">":r"\TPcompare{gt}",
    "<=":r"\TPcompare{le}",">=":r"\TPcompare{ge}",
    "quotient":r"\TPquotrem{0}","remainder":r"\TPquotrem{1}","modulo":r"\TPquotrem{2}",
    "numerator":r"\TPone\TPexpect{\the\TPleft}{1}\TPnumber{\TPA{\the\TPleft}}",
    "denominator":r"\TPone\TPexpect{\the\TPleft}{1}\TPnumber{\TPB{\the\TPleft}}",
    "abs":r"\TPone\TPreadnum\TPnum=\TPa\relax\TPden=\TPb\relax\ifnum\TPnum<0\multiply\TPnum by-1\fi\TPnumvalue",
    "cons":r"\TPtwo\TPpair","car":r"\TPcar","cdr":r"\TPcdr",
    "set-car!":r"\TPmutpair{a}","set-cdr!":r"\TPmutpair{b}",
    "null?":r"\TPtagpred{3}","pair?":r"\TPtagpred{4}","number?":r"\TPtagpred{1}",
    "integer?":r"\TPintegerpred","boolean?":r"\TPtagpred{2}","symbol?":r"\TPtagpred{6}",
    "string?":r"\TPtagpred{5}","char?":r"\TPtagpred{10}","vector?":r"\TPtagpred{11}",
    "procedure?":r"\TPprocpred","eq?":r"\TPeqv","eqv?":r"\TPeqv","not":r"\TPone\TPbool{\TPleft=1}",
    "list":r"\TPpush{\TPargs}","apply":r"\TPapply",
    "call-with-current-continuation":r"\TPcallcc","values":r"\TPvalues","call-with-values":r"\TPcallvalues",
    "display":r"\TPdisplay{0}","write":r"\TPdisplay{1}","newline":r"\TPnewline",
    "make-vector":r"\TPmakeindexed{11}","vector":r"\TPindexed{11}","vector-length":r"\TPlength{11}",
    "vector-ref":r"\TPref{11}","vector-set!":r"\TPsetindex{11}",
    "make-string":r"\TPmakeindexed{5}","string":r"\TPindexed{5}","string-length":r"\TPlength{5}",
    "string-ref":r"\TPref{5}","string-set!":r"\TPsetindex{5}",
    "char->integer":r"\TPcharcode","integer->char":r"\TPcharfromnum",
    "symbol->string":r"\TPsymbolstring","string->symbol":r"\TPstringsymbol",
    "string=?":r"\TPstringeq","char=?":r"\TPcharcmp{=}","char<?":r"\TPcharcmp{<}",
    "tex:tokens?":r"\TPtagpred{14}","tex:tokens->string":r"\TPtokstring","tex:render":r"\TPrenderstring",
    "error":r"\TPerrorvalue","unspecified":r"\TPpush{4}",
}
assert set(PRIMS)==set(PRIMITIVE_BODIES)
PRIMITIVE_CODE="\n".join(
    rf"\expandafter\def\csname TPprim:{i}\endcsname{{{PRIMITIVE_BODIES[name]}}}"
    for i,name in enumerate(PRIMS,1))

# These definitions are compiled exactly like the user's Scheme program.
STDLIB = r'''
(define-syntax let
  (syntax-rules ()
    ((_ ((name val) ...) body ...) ((lambda (name ...) body ...) val ...))
    ((_ tag ((name val) ...) body ...)
     ((letrec ((tag (lambda (name ...) body ...))) tag) val ...))))
(define-syntax let*
  (syntax-rules ()
    ((_ () body ...) (let () body ...))
    ((_ ((name val) more ...) body ...)
     (let ((name val)) (let* (more ...) body ...)))))
(define-syntax and
  (syntax-rules ()
    ((_) #t) ((_ a) a) ((_ a b ...) (if a (and b ...) #f))))
(define-syntax or
  (syntax-rules ()
    ((_) #f) ((_ a) a)
    ((_ a b ...) (let ((saved a)) (if saved saved (or b ...))))))
(define-syntax cond
  (syntax-rules (else =>)
    ((_) (unspecified))
    ((_ (else e ...)) (begin e ...))
    ((_ (test => receiver) rest ...)
     (let ((saved test)) (if saved (receiver saved) (cond rest ...))))
    ((_ (test) rest ...)
     (let ((saved test)) (if saved saved (cond rest ...))))
    ((_ (test e ...) rest ...) (if test (begin e ...) (cond rest ...)))))
(define-syntax case-clauses
  (syntax-rules (else)
    ((_ key) (unspecified))
    ((_ key (else e ...)) (begin e ...))
    ((_ key ((datum ...) e ...) rest ...)
     (if (memv key '(datum ...)) (begin e ...) (case-clauses key rest ...)))))
(define-syntax case
  (syntax-rules ()
    ((_ key clause ...)
     (let ((saved key)) (case-clauses saved clause ...)))))
(define-syntax do-step
  (syntax-rules () ((_ var) var) ((_ var step) step)))
(define-syntax do
  (syntax-rules ()
    ((_ ((var init step ...) ...) (test result ...) command ...)
     (let loop ((var init) ...)
       (if test (begin (unspecified) result ...)
         (begin command ... (loop (do-step var step ...) ...)))))))
(define-syntax delay
  (syntax-rules () ((_ expr) (make-promise (lambda () expr)))))
(define-syntax when
  (syntax-rules () ((_ test body ...) (if test (begin body ...) (unspecified)))))
(define-syntax unless
  (syntax-rules () ((_ test body ...) (if test (unspecified) (begin body ...)))))
(define (make-promise thunk)
  (let ((done #f) (result #f))
    (lambda () (if done result
      (let ((v (thunk))) (if done result (begin (set! result v) (set! done #t) result)))))))
(define (force promise) (promise))
(define (caar x) (car (car x))) (define (cadr x) (car (cdr x)))
(define (cdar x) (cdr (car x))) (define (cddr x) (cdr (cdr x)))
(define (caaar x) (car (caar x))) (define (caadr x) (car (cadr x)))
(define (cadar x) (car (cdar x))) (define (caddr x) (car (cddr x)))
(define (cdaar x) (cdr (caar x))) (define (cdadr x) (cdr (cadr x)))
(define (cddar x) (cdr (cdar x))) (define (cdddr x) (cdr (cddr x)))
(define (caaaar x) (car (caaar x))) (define (caaadr x) (car (caadr x)))
(define (caadar x) (car (cadar x))) (define (caaddr x) (car (caddr x)))
(define (cadaar x) (car (cdaar x))) (define (cadadr x) (car (cdadr x)))
(define (caddar x) (car (cddar x))) (define (cadddr x) (car (cdddr x)))
(define (cdaaar x) (cdr (caaar x))) (define (cdaadr x) (cdr (caadr x)))
(define (cdadar x) (cdr (cadar x))) (define (cdaddr x) (cdr (caddr x)))
(define (cddaar x) (cdr (cdaar x))) (define (cddadr x) (cdr (cdadr x)))
(define (cdddar x) (cdr (cddar x))) (define (cddddr x) (cdr (cdddr x)))
(define (list? xs)
  (let loop ((slow xs) (fast xs))
    (cond ((null? fast) #t) ((not (pair? fast)) #f)
      ((null? (cdr fast)) #t) ((not (pair? (cdr fast))) #f)
      ((eq? (cdr slow) (cddr fast)) #f)
      (else (loop (cdr slow) (cddr fast))))))
(define (length xs)
  (let loop ((xs xs) (n 0)) (if (null? xs) n (loop (cdr xs) (+ n 1)))))
(define (reverse xs)
  (let loop ((xs xs) (out '())) (if (null? xs) out (loop (cdr xs) (cons (car xs) out)))))
(define (append2 a b) (if (null? a) b (cons (car a) (append2 (cdr a) b))))
(define (append . lists)
  (cond ((null? lists) '()) ((null? (cdr lists)) (car lists))
        (else (append2 (car lists) (apply append (cdr lists))))))
(define (list-tail xs n)
  (if (= n 0) xs (if (< n 0) (error "negative list index") (list-tail (cdr xs) (- n 1)))))
(define (list-ref xs n) (car (list-tail xs n)))
(define (memq x xs) (cond ((null? xs) #f) ((eq? x (car xs)) xs) (else (memq x (cdr xs)))))
(define (memv x xs) (cond ((null? xs) #f) ((eqv? x (car xs)) xs) (else (memv x (cdr xs)))))
(define (member x xs) (cond ((null? xs) #f) ((equal? x (car xs)) xs) (else (member x (cdr xs)))))
(define (assq x xs) (cond ((null? xs) #f) ((eq? x (caar xs)) (car xs)) (else (assq x (cdr xs)))))
(define (assv x xs) (cond ((null? xs) #f) ((eqv? x (caar xs)) (car xs)) (else (assv x (cdr xs)))))
(define (assoc x xs) (cond ((null? xs) #f) ((equal? x (caar xs)) (car xs)) (else (assoc x (cdr xs)))))
(define (map1 f xs) (if (null? xs) '() (cons (f (car xs)) (map1 f (cdr xs)))))
(define (any-null? xs) (and (pair? xs) (or (null? (car xs)) (any-null? (cdr xs)))))
(define (all-null? xs) (or (null? xs) (and (null? (car xs)) (all-null? (cdr xs)))))
(define (map f xs . more)
  (let ((lists (cons xs more)))
    (let loop ((ls lists))
      (if (all-null? ls) '()
        (if (any-null? ls) (error "map length mismatch")
          (cons (apply f (map1 car ls)) (loop (map1 cdr ls))))))))
(define (for-each f xs . more)
  (let loop ((ls (cons xs more)))
    (if (all-null? ls) (unspecified)
      (if (any-null? ls) (error "for-each length mismatch")
        (begin (apply f (map1 car ls)) (loop (map1 cdr ls)))))))
(define (fold-left f z xs) (if (null? xs) z (fold-left f (f z (car xs)) (cdr xs))))
(define (fold-right f z xs) (if (null? xs) z (f (car xs) (fold-right f z (cdr xs)))))
(define (filter f xs)
  (cond ((null? xs) '()) ((f (car xs)) (cons (car xs) (filter f (cdr xs))))
        (else (filter f (cdr xs)))))
(define (list->vector xs) (apply vector xs))
(define (vector->list v)
  (let loop ((i (- (vector-length v) 1)) (out '()))
    (if (< i 0) out (loop (- i 1) (cons (vector-ref v i) out)))))
(define (vector-fill! v fill)
  (do ((i 0 (+ i 1))) ((= i (vector-length v))) (vector-set! v i fill)))
(define (string->list s)
  (let loop ((i (- (string-length s) 1)) (out '()))
    (if (< i 0) out (loop (- i 1) (cons (string-ref s i) out)))))
(define (list->string xs) (apply string xs))
(define (string-copy s) (list->string (string->list s)))
(define (string-fill! s c)
  (do ((i 0 (+ i 1))) ((= i (string-length s))) (string-set! s i c)))
(define (substring s start end)
  (if (or (< start 0) (< end start) (> end (string-length s))) (error "substring bounds")
    (let ((out (make-string (- end start))))
      (do ((i start (+ i 1))) ((= i end) out)
        (string-set! out (- i start) (string-ref s i))))))
(define (string-append . ss) (list->string (apply append (map1 string->list ss))))
(define (string<? a b)
  (let loop ((i 0))
    (cond ((= i (string-length b)) #f) ((= i (string-length a)) #t)
          ((char<? (string-ref a i) (string-ref b i)) #t)
          ((char=? (string-ref a i) (string-ref b i)) (loop (+ i 1)))
          (else #f))))
(define (string>? a b) (string<? b a))
(define (string<=? a b) (not (string<? b a)))
(define (string>=? a b) (not (string<? a b)))
(define (char>? a b) (char<? b a))
(define (char<=? a b) (not (char<? b a)))
(define (char>=? a b) (not (char<? a b)))
(define (char-upper-case? c) (<= 65 (char->integer c) 90))
(define (char-lower-case? c) (<= 97 (char->integer c) 122))
(define (char-alphabetic? c) (or (char-upper-case? c) (char-lower-case? c)))
(define (char-numeric? c) (<= 48 (char->integer c) 57))
(define (char-whitespace? c) (or (= (char->integer c) 32) (<= 9 (char->integer c) 13)))
(define (char-upcase c) (if (char-lower-case? c) (integer->char (- (char->integer c) 32)) c))
(define (char-downcase c) (if (char-upper-case? c) (integer->char (+ (char->integer c) 32)) c))
(define (char-ci=? a b) (char=? (char-downcase a) (char-downcase b)))
(define (char-ci<? a b) (char<? (char-downcase a) (char-downcase b)))
(define (char-ci>? a b) (char-ci<? b a))
(define (char-ci<=? a b) (not (char-ci<? b a)))
(define (char-ci>=? a b) (not (char-ci<? a b)))
(define (string-downcase s) (list->string (map1 char-downcase (string->list s))))
(define (string-ci=? a b) (string=? (string-downcase a) (string-downcase b)))
(define (string-ci<? a b) (string<? (string-downcase a) (string-downcase b)))
(define (string-ci>? a b) (string-ci<? b a))
(define (string-ci<=? a b) (not (string-ci<? b a)))
(define (string-ci>=? a b) (not (string-ci<? a b)))
(define (equal? a b)
  (cond ((eqv? a b) #t)
    ((and (pair? a) (pair? b)) (and (equal? (car a) (car b)) (equal? (cdr a) (cdr b))))
    ((and (string? a) (string? b)) (string=? a b))
    ((and (vector? a) (vector? b)) (equal? (vector->list a) (vector->list b)))
    (else #f)))
(define (zero? n) (= n 0)) (define (positive? n) (> n 0)) (define (negative? n) (< n 0))
(define (even? n) (= (remainder n 2) 0)) (define (odd? n) (not (even? n)))
(define (rational? n) (number? n)) (define (real? n) (number? n)) (define (complex? n) (number? n))
(define (exact? n) (number? n)) (define (inexact? n) #f)
(define (inexact->exact n) (if (number? n) n (error "not a number")))
(define (max x . xs) (fold-left (lambda (a b) (if (> a b) a b)) x xs))
(define (min x . xs) (fold-left (lambda (a b) (if (< a b) a b)) x xs))
(define (gcd2 a b) (if (= b 0) (abs a) (gcd2 b (remainder a b))))
(define (gcd . ns) (fold-left gcd2 0 ns))
(define (lcm2 a b) (if (or (= a 0) (= b 0)) 0 (abs (* (quotient a (gcd2 a b)) b))))
(define (lcm . ns) (fold-left lcm2 1 ns))
(define (truncate n) (quotient (numerator n) (denominator n)))
(define (floor n) (let ((i (truncate n))) (if (> i n) (- i 1) i)))
(define (ceiling n) (let ((i (truncate n))) (if (< i n) (+ i 1) i)))
(define (round n)
  (let* ((a (floor n)) (d (- n a)))
    (cond ((< d 1/2) a) ((> d 1/2) (+ a 1)) ((even? a) a) (else (+ a 1)))))
(define (expt a n)
  (if (not (integer? n)) (error "noninteger exponent")
    (if (< n 0) (/ 1 (expt a (- n)))
      (let loop ((a a) (n n) (out 1))
        (cond ((= n 0) out) ((= n 1) (* a out))
              ((even? n) (loop (* a a) (quotient n 2) out))
              (else (loop a (- n 1) (* out a))))))))
(define (digit-char n) (integer->char (if (< n 10) (+ n 48) (+ n 87))))
(define (uint-digits n radix)
  (if (< n radix) (list (digit-char n))
    (append (uint-digits (quotient n radix) radix) (list (digit-char (remainder n radix))))))
(define (number->string n . options)
  (let ((radix (if (null? options) 10 (car options))))
    (if (not (memv radix '(2 8 10 16))) (error "invalid radix")
      (string-append (if (< n 0) "-" "")
        (list->string (uint-digits (abs (numerator n)) radix))
        (if (= (denominator n) 1) ""
          (string-append "/" (list->string (uint-digits (denominator n) radix))))))))
(define (digit-value c)
  (let ((n (char->integer (char-downcase c))))
    (cond ((<= 48 n 57) (- n 48)) ((<= 97 n 102) (- n 87)) (else -1))))
(define (parse-uint s start end radix)
  (if (= start end) #f
    (let loop ((i start) (n 0))
      (if (= i end) n
        (let ((d (digit-value (string-ref s i))))
          (if (or (< d 0) (>= d radix)) #f (loop (+ i 1) (+ (* n radix) d))))))))
(define (string->number s . options)
  (let* ((radix (if (null? options) 10 (car options))) (len (string-length s))
         (negative (and (> len 0) (char=? (string-ref s 0) #\-)))
         (signed (and (> len 0) (or negative (char=? (string-ref s 0) #\+))))
         (start (if signed 1 0)))
    (if (not (memv radix '(2 8 10 16))) #f
      (let loop ((i start))
        (if (or (= i len) (char=? (string-ref s i) #\/))
          (let* ((a (parse-uint s start i radix)) (b (if (= i len) 1 (parse-uint s (+ i 1) len radix))))
            (if (and a b (not (= b 0))) (/ (if negative (- a) a) b) #f))
          (loop (+ i 1)))))))

(define %native-call/cc call-with-current-continuation)
(define %winders '())
(define (%common-tail x y)
  (cond ((eq? x y) x) ((> (length x) (length y)) (%common-tail (cdr x) y))
        ((< (length x) (length y)) (%common-tail x (cdr y)))
        (else (%common-tail (cdr x) (cdr y)))))
(define (%wind-switch target)
  (let ((common (%common-tail %winders target)))
    (let exit ()
      (unless (eq? %winders common)
        (let ((w (car %winders)))
          (set! %winders (cdr %winders))
          ((cdr w))
          (exit))))
    (let enter ((ws target))
      (unless (eq? ws common)
        (enter (cdr ws))
        ((caar ws))
        (set! %winders ws)))))
(define (call-with-current-continuation f)
  (%native-call/cc
    (lambda (k)
      (let ((saved %winders))
        (f (lambda vals (%wind-switch saved) (apply k vals)))))))
(define call/cc call-with-current-continuation)
(define (dynamic-wind before thunk after)
  (before)
  (set! %winders (cons (cons before after) %winders))
  (call-with-values thunk
    (lambda vals
      (set! %winders (cdr %winders))
      (after)
      (apply values vals))))
(define (tex:assert test text) (if test (unspecified) (error text)))
(define (tex:check-register n) (tex:assert (and (integer? n) (<= 0 n 32699)) "reserved or invalid TeX register"))
(define (tex:count-ref n) (tex:check-register n) (light-hatch count value (result integer) (int n)))
(define (tex:count-set! n v) (tex:check-register n) (light-hatch count assign (int n) "=" (int v)))
(define (tex:dimen-ref n) (tex:check-register n) (light-hatch dimen value (result dimension) (int n)))
(define (tex:dimen-set! n sp) (tex:check-register n) (light-hatch dimen assign (int n) "=" (sp sp)))
(define (tex:skip-ref n) (tex:check-register n) (light-hatch the expand (result tokens) (seq (raw "\\skip") (int n))))
(define (tex:catcode-ref c) (light-hatch catcode value (result integer) (int c)))
(define (tex:catcode-set! c k) (light-hatch catcode assign (int c) "=" (int k)))
(define (tex:mathcode-ref c) (light-hatch mathcode value (result integer) (int c)))
(define (tex:mathcode-set! c k) (light-hatch mathcode assign (int c) "=" (int k)))
(define (tex:uccode-ref c) (light-hatch uccode value (result integer) (int c)))
(define (tex:uccode-set! c k) (light-hatch uccode assign (int c) "=" (int k)))
(define (tex:lccode-ref c) (light-hatch lccode value (result integer) (int c)))
(define (tex:lccode-set! c k) (light-hatch lccode assign (int c) "=" (int k)))
(define (tex:sfcode-ref c) (light-hatch sfcode value (result integer) (int c)))
(define (tex:sfcode-set! c k) (light-hatch sfcode assign (int c) "=" (int k)))
(define (tex:mag-ref) (light-hatch mag value (result integer)))
(define (tex:mag-set! n) (light-hatch mag assign "=" (int n)))
(define (tex:escapechar-ref) (light-hatch escapechar value (result integer)))
(define (tex:escapechar-set! n) (light-hatch escapechar assign "=" (int n)))
(define (tex:time) (light-hatch time value (result integer)))
(define (tex:day) (light-hatch day value (result integer)))
(define (tex:month) (light-hatch month value (result integer)))
(define (tex:year) (light-hatch year value (result integer)))
(define (tex:currentgrouplevel) (light-hatch currentgrouplevel value (result integer)))
(define (tex:currentgrouptype) (light-hatch currentgrouptype value (result integer)))
(define (tex:currentiflevel) (light-hatch currentiflevel value (result integer)))
(define (tex:message s) (light-hatch message execute (text-group s)))

(define (tex:skip-set! n width stretch shrink)
  (tex:check-register n)
  (light-hatch skip assign (int n) "=" (seq (sp width) " plus " (sp stretch) " minus " (sp shrink))))
(define (tex:toks-ref n)
  (tex:check-register n) (light-hatch toks value (result tokens) (int n)))
(define (tex:toks-set! n ts)
  (tex:check-register n) (light-hatch toks assign (int n) "=" (native-group ts)))
(define (tex:global-count-set! n v)
  (tex:check-register n) (light-hatch global prefix (seq (raw "\\count") (int n) "=" (int v))))
(define (tex:box-width n) (tex:check-register n) (light-hatch wd value (result dimension) (int n)))
(define (tex:box-height n) (tex:check-register n) (light-hatch ht value (result dimension) (int n)))
(define (tex:box-depth n) (tex:check-register n) (light-hatch dp value (result dimension) (int n)))
(define (tex:check-stream n) (tex:assert (and (integer? n) (<= 0 n 15)) "invalid TeX file stream"))
(define (tex:check-filename s)
  (tex:assert (and (string? s) (> (string-length s) 0)
                   (not (memq #\space (string->list s)))
                   (not (memq #\" (string->list s)))) "use a nonempty filename without spaces or quotes"))
(define (tex:open-input! n file)
  (tex:check-stream n) (tex:check-filename file)
  (light-hatch openin execute (int n) "=" (text file)))
(define (tex:close-input! n) (tex:check-stream n) (light-hatch closein execute (int n)))
(define (tex:open-output! n file)
  (tex:check-stream n) (tex:check-filename file)
  (light-hatch immediate prefix (seq (raw "\\openout") (int n) "=" (text file))))
(define (tex:close-output! n)
  (tex:check-stream n) (light-hatch immediate prefix (seq (raw "\\closeout") (int n))))
(define (tex:write-line! n text)
  (tex:check-stream n)
  (light-hatch immediate prefix (seq (raw "\\write") (int n) (text-group text))))
(define (tex:eof? n)
  (tex:check-stream n)
  (= 1 (light-hatch ifeof branch (result integer) (int n) (tail " 1\\else 0\\fi"))))
(define (tex:read-line n)
  (tex:check-stream n)
  (if (tex:eof? n) #f
    (begin
      (light-hatch begingroup execute)
      (light-hatch endlinechar assign "=" -1)
      (light-hatch readline execute (int n) (seq " to " (cs "TPnativeLine")))
      (let ((line (tex:tokens->string (tex:capture "\\TPnativeLine"))))
        (light-hatch endgroup execute)
        (if (and (tex:eof? n) (= (string-length line) 0)) #f line)))))
(define-syntax tex:group (syntax-rules () ((_ body ...)
  (begin (light-hatch begingroup execute) (let ((result (begin body ...))) (light-hatch endgroup execute) result)))))
(define-syntax tex:define (syntax-rules () ((_ name params replacement)
  (light-hatch def execute (cs name) (raw params) (group replacement)))))
(define-syntax tex:gdefine (syntax-rules () ((_ name params replacement)
  (light-hatch gdef execute (cs name) (raw params) (group replacement)))))
(define-syntax tex:edefine (syntax-rules () ((_ name params replacement)
  (light-hatch edef execute (cs name) (raw params) (group replacement)))))
(define-syntax tex:xdefine (syntax-rules () ((_ name params replacement)
  (light-hatch xdef execute (cs name) (raw params) (group replacement)))))
(define-syntax tex:let (syntax-rules () ((_ dest source)
  (light-hatch let execute (cs dest) "=" (cs source)))))
(define-syntax tex:input (syntax-rules () ((_ file) (light-hatch input execute (raw file)))))
(define-syntax tex:relax (syntax-rules () ((_) (light-hatch relax execute))))
;; R5RS-style ports, backed by TeX's line-oriented streams. TeX strips
;; trailing spaces in input and writes whole lines; this is not a byte I/O API.
(define %port-tag (vector 'texpresso-port))
(define %eof (vector 'texpresso-eof))
(define %open-inputs (make-vector 16 #f))
(define %open-outputs (make-vector 16 #f))
(define %native-display display)
(define %native-write write)
(define %native-newline newline)
(define (%port direction slot)
  (vector %port-tag direction slot #f '() #f))
(define %current-in (%port 'input -1))
(define %current-out (%port 'output 16))
(define (%port? p direction)
  (and (vector? p) (= (vector-length p) 6)
       (eq? %port-tag (vector-ref p 0)) (eq? direction (vector-ref p 1))))
(define (input-port? p) (%port? p 'input))
(define (output-port? p) (%port? p 'output))
(define (eof-object? x) (eq? x %eof))
(define (current-input-port) %current-in)
(define (current-output-port) %current-out)
(define (%check-port p direction)
  (tex:assert (and (%port? p direction) (not (vector-ref p 3))) "invalid or closed port")
  p)
(define (%alloc-stream registry)
  (let loop ((i 0))
    (cond ((= i 16) (error "no available TeX streams"))
          ((vector-ref registry i) (loop (+ i 1)))
          (else (vector-set! registry i #t) i))))
(define (open-input-file file)
  (let ((n (%alloc-stream %open-inputs)))
    (tex:open-input! n file)
    (if (tex:eof? n)
      (begin (vector-set! %open-inputs n #f) (error "cannot open input file"))
      (%port 'input n))))
(define (open-output-file file)
  (let ((n (%alloc-stream %open-outputs))) (tex:open-output! n file) (%port 'output n)))
(define (close-input-port p)
  (%check-port p 'input)
  (let ((n (vector-ref p 2)))
    (when (>= n 0) (tex:close-input! n) (vector-set! %open-inputs n #f))
    (vector-set! p 3 #t)))
(define (%flush-output p force)
  (let ((n (vector-ref p 2)) (chars (vector-ref p 4)))
    (when (or force (not (null? chars)))
      (if (= n 16)
        (begin (for-each %native-display (reverse chars)) (%native-newline))
        (tex:write-line! n (list->string (reverse chars))))
      (vector-set! p 4 '()))))
(define (close-output-port p)
  (%check-port p 'output)
  (%flush-output p #f)
  (let ((n (vector-ref p 2)))
    (when (< n 16) (tex:close-output! n) (vector-set! %open-outputs n #f))
    (vector-set! p 3 #t)))
(define (%choose-port options default)
  (cond ((null? options) default)
        ((null? (cdr options)) (car options))
        (else (error "expected at most one optional port"))))
(define (write-char c . options)
  (let ((p (%check-port (%choose-port options %current-out) 'output)))
    (if (not (char? c)) (error "write-char expects a character")
      (if (char=? c #\newline)
        (if (= (vector-ref p 2) 16) (%native-newline) (%flush-output p #t))
        (if (= (vector-ref p 2) 16) (%native-display c)
          (vector-set! p 4 (cons c (vector-ref p 4))))))))
(define (display obj . options)
  (let ((p (%check-port (%choose-port options %current-out) 'output)))
    (if (and (= (vector-ref p 2) 16) (not (string? obj)))
      (%native-display obj)
      (for-each (lambda (c) (write-char c p))
        (string->list (if (string? obj) obj (tex:render obj #f)))))))
(define (write obj . options)
  (let ((p (%check-port (%choose-port options %current-out) 'output)))
    (if (= (vector-ref p 2) 16) (%native-write obj)
      (for-each (lambda (c) (write-char c p)) (string->list (tex:render obj #t))))))
(define (newline . options) (write-char #\newline (%choose-port options %current-out)))
(define (%terminal-line)
  (light-hatch begingroup execute)
  (light-hatch endlinechar assign "=" -1)
  (light-hatch readline execute -1 (seq " to " (cs "TPnativeLine")))
  (let ((line (tex:tokens->string (tex:capture "\\TPnativeLine"))))
    (light-hatch endgroup execute) line))
(define (%refill p)
  (%check-port p 'input)
  (when (and (null? (vector-ref p 4)) (not (vector-ref p 5)))
    (let ((n (vector-ref p 2)))
      (let ((line (if (= n -1) (%terminal-line) (tex:read-line n))))
        (if line (vector-set! p 4 (append (string->list line) (list #\newline)))
          (vector-set! p 5 #t))))))
(define (peek-char . options)
  (let ((p (%choose-port options %current-in)))
    (%refill p)
    (if (vector-ref p 5) %eof (car (vector-ref p 4)))))
(define (read-char . options)
  (let* ((p (%choose-port options %current-in)) (c (peek-char p)))
    (unless (eof-object? c) (vector-set! p 4 (cdr (vector-ref p 4))))
    c))
(define (char-ready? . options)
  (let ((p (%check-port (%choose-port options %current-in) 'input)))
    (or (not (= (vector-ref p 2) -1)) (pair? (vector-ref p 4)) (vector-ref p 5))))
(define (call-with-input-file file f)
  (let ((p (open-input-file file)))
    (dynamic-wind (lambda () (unspecified)) (lambda () (f p)) (lambda () (close-input-port p)))))
(define (call-with-output-file file f)
  (let ((p (open-output-file file)))
    (dynamic-wind (lambda () (unspecified)) (lambda () (f p)) (lambda () (close-output-port p)))))
(define (with-input-from-file file thunk)
  (call-with-input-file file (lambda (p)
    (let ((old %current-in))
      (dynamic-wind (lambda () (set! %current-in p)) thunk (lambda () (set! %current-in old)))))))
(define (with-output-to-file file thunk)
  (call-with-output-file file (lambda (p)
    (let ((old %current-out))
      (dynamic-wind (lambda () (set! %current-out p)) thunk (lambda () (set! %current-out old)))))))
;; Native runtime reader for the exact numeric/ASCII datum profile; no Python
;; or compiler invocation at runtime.
(define (%delim? c)
  (or (eof-object? c) (char-whitespace? c)
      (memv c '(#\( #\) #\" #\' #\` #\, #\;))))
(define (%skip p)
  (let ((c (peek-char p)))
    (cond ((eof-object? c) c)
          ((char-whitespace? c) (read-char p) (%skip p))
          ((char=? c #\;) (let loop ((d (read-char p)))
             (if (or (eof-object? d) (char=? d #\newline)) (%skip p) (loop (read-char p)))))
          (else c))))
(define (%word p first)
  (let loop ((chars (list first)))
    (if (%delim? (peek-char p)) (list->string (reverse chars))
      (loop (cons (read-char p) chars)))))
(define (%quoted-string p)
  (let loop ((chars '()))
    (let ((c (read-char p)))
      (cond ((eof-object? c) (error "unterminated string"))
            ((char=? c #\") (list->string (reverse chars)))
            ((char=? c #\\)
             (let ((d (read-char p)))
               (if (or (eof-object? d) (not (or (char=? d #\") (char=? d #\\))))
                 (error "invalid R5RS string escape") (loop (cons d chars)))))
            (else (loop (cons c chars)))))))
(define (%datum-list p)
  (let loop ((rev '()))
    (let ((c (%skip p)))
      (cond ((eof-object? c) (error "unclosed list"))
            ((char=? c #\)) (read-char p) (reverse rev))
            (else
             (let ((x (%read-datum p)))
               (if (and (symbol? x) (string=? (symbol->string x) "."))
                   (begin
                     (when (null? rev) (error "dot without head"))
                     (let ((tail (%read-datum p)) (close (%skip p)))
                       (unless (and (char? close) (char=? close #\))) (error "malformed dotted list"))
                       (read-char p)
                       (append2 (reverse rev) tail)))
                   (loop (cons x rev)))))))))
(define (%read-sharp p)
  (let ((c (read-char p)))
    (cond ((eof-object? c) (error "incomplete # datum"))
          ((char=? c #\() (let ((lst (%datum-list p)))
                           (if (list? lst) (list->vector lst) (error "improper vector"))))
          ((char=? c #\\)
           (let ((first (read-char p)))
             (if (eof-object? first) (error "missing character")
               (if (%delim? first) first
                 (let ((word (%word p first)))
                   (cond ((string-ci=? word "space") #\space)
                         ((string-ci=? word "newline") #\newline)
                         ((= (string-length word) 1) (string-ref word 0))
                         (else (error "invalid character name"))))))))
          (else
           (let* ((word (string-downcase (%word p c))) (len (string-length word)))
             (cond ((string=? word "t") #t) ((string=? word "f") #f)
               ((> len 1)
                (let* ((r (string-ref word 0))
                       (base (cond ((char=? r #\b) 2) ((char=? r #\o) 8)
                                   ((char=? r #\d) 10) ((char=? r #\x) 16) ((char=? r #\e) 10)
                                   (else #f))))
                  (if base (let ((n (string->number (substring word 1 len) base)))
                             (if n n (error "invalid exact number")))
                    (error "unsupported # syntax"))))
               (else (error "unsupported # syntax"))))))))
(define (%required-datum p)
  (let ((d (%read-datum p))) (if (eof-object? d) (error "missing datum") d)))
(define (%read-datum p)
  (let ((c (%skip p)))
    (if (eof-object? c) c
      (begin (read-char p)
        (cond ((char=? c #\() (%datum-list p))
              ((char=? c #\)) (error "unexpected closing parenthesis"))
              ((char=? c #\") (%quoted-string p))
              ((char=? c #\') (list 'quote (%required-datum p)))
              ((char=? c #\`) (list 'quasiquote (%required-datum p)))
              ((char=? c #\,) (if (and (char? (peek-char p)) (char=? (peek-char p) #\@))
                (begin (read-char p) (list 'unquote-splicing (%required-datum p)))
                (list 'unquote (%required-datum p))))
              ((char=? c #\#) (%read-sharp p))
              (else (let* ((w (%word p c)) (n (string->number w)))
                      (if n n (string->symbol (string-downcase w))))))))))
(define (read . options) (%read-datum (%choose-port options %current-in)))

'''

# Additional portable shims from the catalogue are generated at compiler
# construction time rather than duplicated from an independent primitive list.
def autogenerated_shims(cat):
    lines=[]
    scanners={"integer","register_index","character_code","font_family","font_parameter",
              "stream_index","output_stream","delimiter_code","math_code"}
    for name,p in cat.entries.items():
        if not re.fullmatch(r"[a-z]+",name): continue
        forms=p["formal_parameters"]
        if "value" not in forms:continue
        params=forms["value"];result=p["result"]["value"]
        if result not in ("integer","dimension","glue","muglue","token_list"):continue
        if any(q["type"] not in scanners or q.get("optional") for q in params):continue
        args=[f"a{i}" for i in range(len(params))]
        guard="".join(f"(tex:check-register {a}) " for a,q in zip(args,params) if q["type"]=="register_index")
        fragment=" ".join(f"(int {a})" for a in args)
        mode=result if result in ("integer","dimension") else "tokens"
        lines.append(f"(define (tex:param-{name} {' '.join(args)}) {guard}(light-hatch {name} value (result {mode}) {fragment}))")
        assign=forms.get("assign")
        if not assign or name=="globaldefs":continue
        if len(assign)!=len(params)+2 or assign[-2]["type"]!="optional_equals":continue
        if [q["type"] for q in assign[:len(params)]]!=[q["type"] for q in params]:continue
        rhs=assign[-1]["type"]
        wrap={"integer":"int","dimension":"sp","glue":"native","muglue":"native","token_list":"native-group"}.get(rhs)
        if wrap:
            lines.append(f'(define (tex:param-{name}-set! {" ".join(args)} value) {guard}(light-hatch {name} assign {fragment} "=" ({wrap} value)))')
    return "\n".join(lines)

def main(argv=None):
    ap=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    default=pathlib.Path(__file__).with_name("TeXPrimitives.yaml")
    ap.add_argument("source",nargs="?",help="Scheme source file; - for stdin")
    ap.add_argument("-o","--output",help="TeX output file; - for stdout")
    ap.add_argument("--catalogue",type=pathlib.Path,default=default,help="semantic TeXPrimitives.yaml")
    ap.add_argument("--no-stdlib",action="store_true")
    ap.add_argument("-I","--include",action="append",default=[],metavar="SCHEME",help="compile additional source before main source (repeatable)")
    ap.add_argument("--steps",type=int,default=1000000)
    ap.add_argument("--module",action="store_true",help="omit final TeX end; input this file in a native TeX program")
    ap.add_argument("--list-primitives",action="store_true")
    ap.add_argument("--describe",metavar="PRIMITIVE")
    ap.add_argument("--dump-stdlib",action="store_true")
    ap.add_argument("--hatch-audit",type=pathlib.Path,help="write primitive/form/Press Algebra usage as JSON")
    args=ap.parse_args(argv)
    try:
        cat=Catalogue(args.catalogue)
        if args.list_primitives:
            for n,p in cat.entries.items():print(repr(n),p["introduced"],",".join(p["formal_parameters"]))
            return 0
        if args.describe:
            name=args.describe.removeprefix("\\")
            need(name in cat.entries,f"unknown primitive {name}")
            print(yaml.safe_dump(cat.entries[name],sort_keys=False,allow_unicode=True));return 0
        if args.dump_stdlib:
            print(STDLIB);print(autogenerated_shims(cat));return 0
        need(args.source,"provide a Scheme file or -")
        need(0<args.steps<=2147483647,"invalid execution fuel")
        source=sys.stdin.read() if args.source=="-" else pathlib.Path(args.source).read_text(encoding="utf-8")
        c=Compiler(cat,not args.no_stdlib,args.steps,args.module)
        forms=[]
        for path in args.include: forms.extend(read_scheme(pathlib.Path(path).read_text(encoding="utf-8")))
        forms.extend(read_scheme(source))
        if not args.no_stdlib: forms=read_scheme(autogenerated_shims(cat))+forms
        tex=c.compile(forms)
        output=args.output or ("-" if args.source=="-" else str(pathlib.Path(args.source).with_suffix(".tex")))
        if output=="-":sys.stdout.write(tex)
        else:
            dest=pathlib.Path(output)
            need(args.source=="-" or dest.resolve()!=pathlib.Path(args.source).resolve(),"output would overwrite Scheme source")
            dest.write_text(tex,encoding="utf-8")
        if args.hatch_audit:args.hatch_audit.write_text(json.dumps(c.hatches,indent=2,ensure_ascii=False)+"\n")
        return 0
    except (CompileError,OSError,ValueError,RecursionError,KeyError,TypeError,yaml.YAMLError) as e:
        print(f"TeXPresso: {e}",file=sys.stderr);return 1

if __name__=="__main__":
    raise SystemExit(main())
