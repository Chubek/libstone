"""Bounded native and Extens1bl macro expansion over preprocessed text."""
from __future__ import annotations
from dataclasses import dataclass,replace
import json
import re
from .native import Error
from .expressions import IDENT,split_args,strip_comment
from .profiles import _json

DIRECTIVE=re.compile(r"\.([A-Za-z_][A-Za-z0-9_]*)\b(?:\s+(.*))?\Z")
MACRO=re.compile(r"!([A-Za-z_][A-Za-z0-9_]*)(?:\s+(.*))?\Z")
INLINE=re.compile(r"@\{([A-Za-z]+)(?::(i64|string))?\|(.*?)\}@",re.DOTALL)
def parse_directive(text):
    m=DIRECTIVE.fullmatch(text)
    return (m[1],m[2] or "") if m else None

@dataclass(frozen=True)
class SourcePosition:
    file:str
    line:int
    column:int

@dataclass(frozen=True)
class SourceLine:
    text:str
    file:str
    line:int
    trace:tuple=()
    position:SourcePosition|None=None
    def location(self):
        if self.position:return f"{self.position.file}:{self.position.line}:{self.position.column}"
        return f"{self.file}:{self.line}"
@dataclass(frozen=True)
class Macro:
    params:tuple
    body:tuple
    language:str|None=None
class Expander:
    def __init__(self,registry,db,scripts=None):
        self.registry=registry;self.db=db;self.scripts=scripts;self.macros={}
        self.serial=0;self.total=0;self.bytes=0
    def gensym(self,prefix):
        if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]{0,80}",prefix):raise Error("invalid generated label prefix")
        self.serial+=1;return f"__aa_{self.serial}_{prefix}"
    def evaluate(self,lang,source,kind,args=()):
        if self.scripts is None:raise Error("Extens1bl scripts require explicit script support")
        return self.scripts.evaluate(lang,source,kind,self.db,args,self.gensym)
    def inline(self,text,args):
        def replace(m):
            value=self.evaluate(m[1],m[3],m[2] or "string",args)
            s=str(value)
            if not re.fullmatch(r"[A-Za-z0-9_.$%@+\-]+",s) or len(s)>4096:raise Error("inline script must return a single assembly token")
            return s
        return INLINE.sub(replace,text)
    def script_rows(self,lang,source,args,ln):
        rows=self.evaluate(lang,source,"list<map<string>>",args)
        if not isinstance(rows,list) or len(rows)>4096:raise Error("script result row limit")
        out=[]
        for row in rows:
            if type(row) is not dict:raise Error("script row must be a map")
            k=row.get("kind")
            if k=="instruction" and set(row)=={"kind","text"}:
                text=row["text"]
                if text.lstrip().startswith((".","!")) or ":" in text:raise Error("script instruction cannot escape its node kind")
            elif k=="record" and set(row)=={"kind","op","operands"}:
                if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*",row["op"]):raise Error("invalid record operation")
                text=".op "+row["op"]+" "+json.dumps(_json(row["operands"]),separators=(",",":"))
            elif k=="label" and set(row)=={"kind","name"}:
                if not IDENT.fullmatch(row["name"]) or not row["name"].startswith("__aa_"):raise Error("script label must be generated hygienically")
                text=row["name"]+":"
            elif k=="directive" and set(row)=={"kind","text"}:
                text=row["text"];d=parse_directive(text)
                if d is None or self.registry.get(d[0]).phase!="layout":raise Error("script directive must be a layout directive")
            else:raise Error("invalid script AST node")
            if not isinstance(text,str) or not text or len(text)>65536 or "\r" in text or "\n" in text or "\0" in text:raise Error("invalid script AST text")
            out.append(replace(ln,text=text,trace=ln.trace+(f"{lang} expansion",)))
        return out
    def emit(self,line,out):
        self.total+=1;self.bytes+=len(line.text.encode())
        if self.total>100000 or self.bytes>4*1024*1024:raise Error("expanded assembly limit")
        out.append(line)
    def expand(self,source,name,origins=None):
        lines=[SourceLine(s,name,i,position=origins[i-1] if origins is not None else None)
               for i,s in enumerate(source.splitlines(),1)]
        out=[];self._walk(lines,out,0,())
        return out
    def _walk(self,lines,out,depth,params):
        if depth>64:raise Error("macro recursion depth")
        i=0
        while i<len(lines):
            ln=lines[i];i+=1
            try:
                raw=strip_comment(ln.text).strip()
                if not raw:continue
                d=parse_directive(raw)
                if d:
                    directive=self.registry.get(d[0])
                    if directive.phase=="expand":
                        action=directive.action
                        args=[d[1]] if d[1] else []
                        payload=directive.arguments(args)
                        if action in ("define_macro","define_scriptmacro","script_template"):
                            header=payload[0].strip().split(None,2)
                            if action=="define_macro":
                                if not header:raise Error("missing macro name")
                                name=header[0];language=None;parameters=" ".join(header[1:]);ending="end_macro"
                            elif action=="define_scriptmacro":
                                if len(header)<2:raise Error("expected macro name and language")
                                name,language=header[:2];parameters=header[2] if len(header)>2 else "";ending="end_script"
                            else:
                                if len(header)!=1:raise Error("template requires a language")
                                name=None;language=header[0];parameters="";ending="end_script"
                            body=[]
                            while i<len(lines):
                                other=lines[i];i+=1
                                end=parse_directive(other.text.strip())
                                if end and self.registry.get(end[0]).action==ending:
                                    self.registry.get(end[0]).arguments([end[1]] if end[1] else []);break
                                body.append(other)
                            else:raise Error("unterminated macro/template")
                            if name is None:
                                self._walk(self.script_rows(language,"\n".join(x.text for x in body),(),ln),out,depth+1,())
                            else:
                                names=tuple(x.strip() for x in split_args(parameters))
                                if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*",name) or name in self.macros or len(names)>128 or len(set(names))!=len(names) or any(not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*",x) for x in names):
                                    raise Error("invalid/duplicate macro definition")
                                self.macros[name]=Macro(names,tuple(body),language)
                            continue
                        raise Error("unexpected expansion directive")
                raw=self.inline(raw,params)
                m=MACRO.fullmatch(raw)
                if m:
                    if m[1] not in self.macros:raise Error(f"unknown macro {m[1]}")
                    macro=self.macros[m[1]];args=split_args(m[2] or "")
                    if len(args)!=len(macro.params):raise Error("macro argument count")
                    if macro.language:
                        body=self.script_rows(macro.language,"\n".join(x.text for x in macro.body),args,ln)
                    else:
                        binding=dict(zip(macro.params,args));unique={}
                        def label(match):
                            key=match[1]
                            if key not in unique:unique[key]=self.gensym(key)
                            return unique[key]
                        def param(match):
                            return binding.get(match[1],match[0])
                        body=[replace(x,text=re.sub(r"\\([A-Za-z_][A-Za-z0-9_]*)",param,
                              re.sub(r"%%([A-Za-z_][A-Za-z0-9_]*)",label,x.text)),
                              trace=ln.trace+(f"{m[1]} at {ln.location()}",)) for x in macro.body]
                    self._walk(body,out,depth+1,args);continue
                self.emit(replace(ln,text=raw),out)
            except Error as exc:raise Error(f"{ln.location()}: {exc}") from exc
