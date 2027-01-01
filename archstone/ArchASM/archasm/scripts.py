"""Actual Extens1bl C ABI; each expansion gets a fresh isolated session.

Scripts are explicitly trusted, not an OS sandbox.
"""
from __future__ import annotations
import ctypes as C
from pathlib import Path
import re
from .native import Error
from .expressions import integer

class String(C.Structure):
    _fields_=[("data",C.c_void_p),("size",C.c_size_t)]
class Union(C.Union):
    _fields_=[("boolean",C.c_int),("i64",C.c_int64),("f64",C.c_double),("string",String)]
class Value(C.Structure):
    _fields_=[("type",C.c_int),("as_",Union)]
class Tree(C.Structure):pass
Tree._fields_=[("value",Value),("items",C.POINTER(Tree)),("keys",C.POINTER(String)),("count",C.c_size_t)]
Callback=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p,C.POINTER(Value),C.c_size_t)
class Function(C.Structure):
    _fields_=[("name",C.c_char_p),("params",C.POINTER(C.c_int)),("argc",C.c_size_t),("result",C.c_int),("callback",Callback),("user",C.c_void_p)]
def text(s):
    if s.size>1048576:raise Error("script string limit")
    return C.string_at(s.data,s.size).decode("utf-8")
def value(v):
    if v.type==2:return int(v.as_.i64)
    if v.type==4:return text(v.as_.string)
    if v.type==1:return bool(v.as_.boolean)
    raise Error("unsupported script value")
def decode(t,depth=0,budget=None):
    if budget is None:budget=[0]
    budget[0]+=1
    if depth>16 or budget[0]>16384 or t.count>4096:raise Error("script tree limit")
    if t.value.type==5:return [decode(t.items[i],depth+1,budget) for i in range(t.count)]
    if t.value.type==6:
        d={}
        for i in range(t.count):
            k=text(t.keys[i])
            if k in d:raise Error("duplicate script map key")
            d[k]=decode(t.items[i],depth+1,budget)
        return d
    return value(t.value)
class Scripts:
    LANG={"ccamr":1,"lazuli":2,"xtl":3,"tilly":4,"mull":5}
    def __init__(self,path):
        self.lib=C.CDLL(str(Path(path).resolve(strict=True)))
        for n,r,a in [
            ("ex1_abi_version",C.c_uint,[]),("ex1_tree_api_version",C.c_uint,[]),
            ("ex1_available",C.c_int,[C.c_int]),("ex1_registry_new",C.c_void_p,[]),
            ("ex1_registry_free",None,[C.c_void_p]),("ex1_register",C.c_int,[C.c_void_p,C.POINTER(Function)]),
            ("ex1_open",C.c_int,[C.c_void_p,C.c_int,C.POINTER(C.c_void_p)]),("ex1_close",None,[C.c_void_p]),
            ("ex1_return",C.c_int,[C.c_void_p,C.POINTER(Value)]),("ex1_fail",C.c_int,[C.c_void_p,C.c_char_p]),
            ("ex1_eval_tree",C.c_int,[C.c_void_p,C.c_char_p,C.c_size_t,C.c_char_p,C.POINTER(C.POINTER(Tree))]),
            ("ex1_error",C.c_char_p,[C.c_void_p])
        ]:
            f=getattr(self.lib,n);f.restype=r;f.argtypes=a
        if self.lib.ex1_abi_version()!=1 or self.lib.ex1_tree_api_version()!=1:raise Error("Extens1bl ABI mismatch")
    def available(self):
        return [s for s,n in self.LANG.items() if self.lib.ex1_available(n)]
    def evaluate(self,language,source,result_type,db,args,gensym):
        if language not in self.available():raise Error(f"Extens1bl language unavailable: {language}")
        raw=source.encode("utf-8")
        if not raw or len(raw)>65536 or b"\0" in raw:raise Error("script source limit")
        registry=self.lib.ex1_registry_new()
        if not registry:raise Error("cannot create script registry")
        session=C.c_void_p();keep=[]
        regs=db.get("registers") or {}
        def arg(i):
            if type(i) is not int or not 1<=i<=len(args):raise Error("macro argument index out of range")
            return args[i-1]
        def reg(i):
            s=arg(i)
            if not regs:raise Error("target has no registers")
            if s in regs["aliases"]:return regs["aliases"][s]
            if re.fullmatch(re.escape(regs["prefix"])+r"[0-9]+",s):
                n=int(s[len(regs["prefix"]):])
                if 0<=n<regs["count"]:return n
            raise Error("argument is not a target register")
        def kind(i):
            s=arg(i)
            try:reg(i);return "register"
            except Error:pass
            try:integer(s);return "integer"
            except Error:pass
            return "text" if s.startswith('"') else "symbol"
        def register(name,params,result,fn):
            types=(C.c_int*len(params))(*params)
            @Callback
            def callback(call,user,values,count):
                try:
                    if count!=len(params):raise Error("script callback arity")
                    x=fn(*[value(values[i]) for i in range(count)])
                    out=Value();out.type=result
                    if result==4:
                        b=x.encode("utf-8");out.as_.string=String(C.cast(C.c_char_p(b),C.c_void_p),len(b))
                    elif result==2:
                        if not -(1<<63)<=x<1<<63:raise Error("script i64 overflow")
                        out.as_.i64=x
                    elif result==1:out.as_.boolean=int(bool(x))
                    if self.lib.ex1_return(call,C.byref(out)):raise Error("script callback return failed")
                except BaseException as e:self.lib.ex1_fail(call,str(e).encode("utf-8","replace")[:1024])
            desc=Function(("archasm."+name).encode(),types,len(params),result,callback,None)
            keep.append((desc,types,callback,fn))
            if self.lib.ex1_register(registry,C.byref(desc)):raise Error("failed to register script callback")
        try:
            register("target",[],4,lambda:db["architecture"])
            register("argc",[],2,lambda:len(args))
            register("arg",[2],4,arg)
            register("arg_i64",[2],2,lambda i:integer(arg(i)))
            register("arg_reg",[2],2,reg)
            register("arg_kind",[2],4,kind)
            register("feature",[4],1,lambda key:key in db.get("features",()))
            register("gensym",[4],4,gensym)
            if self.lib.ex1_open(registry,self.LANG[language],C.byref(session)):raise Error("cannot open script session")
            result=C.POINTER(Tree)()
            status=self.lib.ex1_eval_tree(session,raw,len(raw),result_type.encode(),C.byref(result))
            if status or not result:raise Error((self.lib.ex1_error(session) or b"script evaluation failed").decode("utf-8","replace"))
            return decode(result.contents)
        finally:
            if session.value:self.lib.ex1_close(session)
            self.lib.ex1_registry_free(registry)
