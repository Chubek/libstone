"""Bounded integer/affine expressions. No eval, host imports, or implicit addresses."""
from __future__ import annotations
from dataclasses import dataclass
import ast
import re
from .native import Error

IDENT=re.compile(r"[A-Za-z_.$][A-Za-z0-9_.$]*\Z")
TOKEN=re.compile(r"\s*(0[xX][0-9a-fA-F]+|0[bB][01]+|0[oO][0-7]+|[0-9]+|[A-Za-z_.$][A-Za-z0-9_.$]*|<<|>>|//|==|!=|<=|>=|[()+*/%~&|^<>-])")
def integer(text):
    if type(text) is int:return text
    if not isinstance(text,str):raise Error("expected integer")
    s=text.strip();sign=-1 if s.startswith("-") else 1;mag=s.lstrip("+-")
    if len(mag)>4096:raise Error("integer magnitude limit")
    if not re.fullmatch(r"[+-]?(?:0[xX][0-9a-fA-F]+|0[bB][01]+|0[oO][0-7]+|[0-9]+)",s):raise Error("invalid integer")
    value=sign*int(mag,0 if mag[:2].lower() in ("0x","0o","0b") else 10)
    if value.bit_length()>4096:raise Error("integer magnitude limit")
    return value

@dataclass(frozen=True)
class Affine:
    value:int=0
    terms:tuple=()
    def __post_init__(self):
        if self.value.bit_length()>4096 or len(self.terms)>128 or any(abs(v)>1<<32 for _,v in self.terms):
            raise Error("expression magnitude/term limit")
    @classmethod
    def symbol(cls,name):return cls(0,((name,1),))
    def add(self,b,sign=1):
        terms=dict(self.terms)
        for k,v in b.terms:terms[k]=terms.get(k,0)+sign*v
        return Affine(self.value+sign*b.value,tuple(sorted((k,v) for k,v in terms.items() if v)))
    def scale(self,k):
        return Affine(self.value*k,tuple((n,c*k) for n,c in self.terms if c*k))
    def absolute(self):
        if self.terms:raise Error("expression requires an absolute value")
        return self.value

def expression(text,lookup):
    if type(text) is int:return Affine(text)
    if not isinstance(text,str) or not text.strip() or len(text)>16384:raise Error("invalid expression")
    text=text.strip();names={};parts=[];pos=0
    while pos<len(text):
        m=TOKEN.match(text,pos)
        if not m:raise Error(f"invalid expression at column {pos+1}")
        t=m[1];pos=m.end()
        if t[0].isdigit():parts.append(str(integer(t)))
        elif IDENT.fullmatch(t):
            name="v"+str(len(names));names[name]=t;parts.append(name)
        else:parts.append(t)
        if len(parts)>256:raise Error("expression token limit")
    try:root=ast.parse(" ".join(parts),mode="eval").body
    except SyntaxError as exc:raise Error("invalid expression syntax") from exc
    def visit(n,depth=0):
        if depth>64:raise Error("expression nesting limit")
        if isinstance(n,ast.Constant) and type(n.value) is int:return Affine(n.value)
        if isinstance(n,ast.Name) and n.id in names:return lookup(names[n.id])
        if isinstance(n,ast.UnaryOp):
            x=visit(n.operand,depth+1)
            if isinstance(n.op,ast.UAdd):return x
            if isinstance(n.op,ast.USub):return x.scale(-1)
            if isinstance(n.op,ast.Invert):return Affine(~x.absolute())
        if isinstance(n,ast.BinOp):
            a=visit(n.left,depth+1);b=visit(n.right,depth+1);op=n.op
            if isinstance(op,ast.Add):return a.add(b)
            if isinstance(op,ast.Sub):return a.add(b,-1)
            if isinstance(op,ast.Mult):
                if not a.terms:return b.scale(a.value)
                if not b.terms:return a.scale(b.value)
                raise Error("nonlinear symbolic expression")
            x,y=a.absolute(),b.absolute()
            if isinstance(op,(ast.LShift,ast.RShift)):
                if not 0<=y<=4096:raise Error("shift count limit")
                return Affine(x<<y if isinstance(op,ast.LShift) else x>>y)
            if isinstance(op,(ast.Div,ast.FloorDiv,ast.Mod)):
                if not y:raise Error("division by zero")
                q=(abs(x)//abs(y))*(-1 if (x<0)!=(y<0) else 1)
                return Affine(x-q*y if isinstance(op,ast.Mod) else q)
            if isinstance(op,ast.BitAnd):return Affine(x&y)
            if isinstance(op,ast.BitOr):return Affine(x|y)
            if isinstance(op,ast.BitXor):return Affine(x^y)
        if isinstance(n,ast.Compare) and len(n.ops)==1:
            a=visit(n.left,depth+1).add(visit(n.comparators[0],depth+1),-1).absolute()
            op=n.ops[0]
            tests={ast.Eq:a==0,ast.NotEq:a!=0,ast.Lt:a<0,ast.LtE:a<=0,ast.Gt:a>0,ast.GtE:a>=0}
            if type(op) in tests:return Affine(int(tests[type(op)]))
        raise Error("unsupported expression construct")
    return visit(root)

def split_args(text):
    if not text.strip():return []
    out=[];start=0;quote=None;escaped=False;stack=[]
    for i,c in enumerate(text):
        if quote:
            if escaped:escaped=False
            elif c=="\\":escaped=True
            elif c==quote:quote=None
            continue
        if c in ("'",'"'):quote=c
        elif c in "([{":stack.append(c)
        elif c in ")]}":
            if not stack or "([{".index(stack.pop())!=")]}".index(c):raise Error("unbalanced operand delimiters")
        elif c=="," and not stack:
            out.append(text[start:i].strip());start=i+1
        if len(stack)>64:raise Error("operand nesting limit")
    if quote or stack:raise Error("unbalanced operand delimiters")
    out.append(text[start:].strip())
    if any(not x for x in out) or len(out)>4096:raise Error("empty or excessive operands")
    return out

def literal_string(text):
    import json
    try:v=json.loads(text)
    except (ValueError,TypeError) as exc:raise Error("expected JSON-quoted string") from exc
    if not isinstance(v,str):raise Error("expected string")
    try:v.encode("utf-8")
    except UnicodeError as exc:raise Error("invalid Unicode string") from exc
    return v

def strip_comment(text):
    # '#' is ArchML's trailing comment marker, but can also prefix an
    # immediate in target syntax. Only whole-line comments and unquoted
    # whitespace-# followed by whitespace are removed here; Target handles
    # its own trailing comments. ';' may terminate PTX instructions.
    if text.lstrip().startswith(("#","//",";")):return ""
    quote=None;escape=False
    for i,c in enumerate(text):
        if quote:
            if escape:escape=False
            elif c=="\\":escape=True
            elif c==quote:quote=None
        elif c in ("'",'"'):quote=c
        elif c=="/" and text[i:i+2]=="//" and i and text[i-1].isspace():return text[:i].rstrip()
        elif c=="#" and i and text[i-1].isspace() and (i+1==len(text) or text[i+1].isspace()):
            return text[:i].rstrip()
    return text.rstrip()
