"""Structured Demiurge frontend. Python-shaped syntax, never executes source.

The HIR is a typed tree; MIR replaces synthesis holes with replayed witnesses;
LIR preserves ordered statements, scopes, effects and callable signatures.
"""
import ast
import builtins
import copy
import json
from pathlib import Path
import sys
import subprocess
from structured_synth import OPS, DEFAULT, scalar, constant, solve, reduce_solve

SCALARS = {"Int", "Bool", "Text", "Void"}
BUILTINS = {"hole", "synthesize", "reduce_hole", "print", "range", "len", "map", "filter", "fold"}
BIN = {ast.Add: "add", ast.Sub: "sub", ast.Mult: "mul", ast.FloorDiv: "div", ast.Mod: "mod"}
CMP = {ast.Eq: "eq", ast.NotEq: "ne", ast.Lt: "lt", ast.LtE: "le", ast.Gt: "gt", ast.GtE: "ge"}

class CompileError(ValueError): pass

def node(kind, typ, **kw): return {"kind": kind, "type": typ, **kw}

def fmt(t):
    if isinstance(t, str): return t
    if t[0] == "Fn": return f"Fn[[{', '.join(map(fmt,t[1]))}], {fmt(t[2])}]"
    return t[0] + "[" + ", ".join(map(fmt,t[1:])) + "]"

def valid_name(n):
    return n.isascii() and n.isidentifier() and not n.startswith("_") and n not in vars(builtins) and n not in BUILTINS | SCALARS | {"List", "Pair", "Fn", "self"}

class Frontend:
    def __init__(self, source, filename):
        self.filename = filename
        self.tree = ast.parse(source, filename)
        self.classes = {}
        self.functions = {}
        self.current = None

    def fail(self, n, message):
        raise CompileError(f"{self.filename}:{getattr(n,'lineno',1)}:{getattr(n,'col_offset',0)+1}: {message}")

    def check_name(self,n,name):
        if not valid_name(name): self.fail(n, "reserved or invalid identifier " + name)

    def annotation(self, n, void=False):
        if isinstance(n, ast.Name):
            t = n.id
            if t in SCALARS or t in self.classes:
                if t == "Void" and not void: self.fail(n, "Void is only a return type")
                return t
        if isinstance(n, ast.Subscript) and isinstance(n.value, ast.Name):
            name = n.value.id; s = n.slice
            if name == "List": return ("List", self.annotation(s))
            if name == "Pair" and isinstance(s, ast.Tuple) and len(s.elts) == 2:
                return ("Pair", *(self.annotation(x) for x in s.elts))
            if name == "Fn" and isinstance(s, ast.Tuple) and len(s.elts) == 2 and isinstance(s.elts[0],ast.List):
                return ("Fn", tuple(self.annotation(x) for x in s.elts[0].elts),
                        self.annotation(s.elts[1], True))
        self.fail(n or self.tree, "expected a type annotation (Int, Bool, Text, List[T], Pair[A,B], Fn[[A],B] or class)")

    def require(self,n,actual,expected):
        if actual == expected: return
        if isinstance(actual,str) and isinstance(expected,str):
            cursor=actual
            while cursor in self.classes and self.classes[cursor]["base"]:
                cursor=self.classes[cursor]["base"]
                if cursor==expected: return
        self.fail(n, f"expected {fmt(expected)}, got {fmt(actual)}")

    def signature(self, f, owner=None):
        self.check_name(f,f.name)
        if len(f.decorator_list)>1 or (f.decorator_list and not (isinstance(f.decorator_list[0],ast.Call) and isinstance(f.decorator_list[0].func,ast.Name) and f.decorator_list[0].func.id=="synthesize")):
            self.fail(f,"only @synthesize(...) is supported")
        if f.args.posonlyargs or f.args.kwonlyargs or f.args.defaults or f.args.vararg or f.args.kwarg:
            self.fail(f,"decorators, variadic, default and keyword-only arguments are unsupported")
        params = []
        for i,a in enumerate(f.args.args):
            if owner and i == 0:
                if a.arg != "self" or a.annotation: self.fail(a,"first method parameter must be unannotated self")
                params.append(("self",owner)); continue
            self.check_name(a,a.arg)
            if a.arg in self.functions or a.arg in self.classes: self.fail(a,"parameter cannot shadow declaration")
            if a.arg in [p[0] for p in params]: self.fail(a,"duplicate parameter")
            if a.annotation is None: self.fail(a,"parameter requires a type")
            params.append((a.arg,self.annotation(a.annotation)))
        if owner and not params: self.fail(f,"method requires self")
        if f.returns is None: self.fail(f,"function requires a return annotation")
        return {"name":f.name, "params":params, "return":self.annotation(f.returns,True), "owner":owner}

    def collect(self):
        for d in self.tree.body:
            if not isinstance(d,(ast.FunctionDef,ast.ClassDef)):
                self.fail(d,"module permits only function and class declarations")
            self.check_name(d,d.name)
            if d.name in self.functions or d.name in self.classes: self.fail(d,"duplicate declaration")
            if isinstance(d,ast.ClassDef): self.classes[d.name]={"name":d.name,"fields":{},"methods":{},"base":None}
            else: self.functions[d.name]=None
        # Class fields and signatures: all nominal types are known.
        for d in self.tree.body:
            if isinstance(d,ast.FunctionDef):
                self.functions[d.name]=self.signature(d)
                continue
            c=self.classes[d.name]
            if d.decorator_list or d.keywords or len(d.bases)>1: self.fail(d,"only one declared base class is supported")
            if d.bases:
                b=d.bases[0]
                if not isinstance(b,ast.Name) or b.id not in self.classes or b.id==d.name:
                    self.fail(b,"unknown or self base class")
                c["base"]=b.id
            for m in d.body:
                if isinstance(m,ast.AnnAssign) and isinstance(m.target,ast.Name) and m.value is None:
                    name=m.target.id; self.check_name(m,name)
                    if name in c["fields"] or name in c["methods"]: self.fail(m,"duplicate class member")
                    c["fields"][name]=self.annotation(m.annotation)
                elif isinstance(m,ast.FunctionDef):
                    if m.name in c["methods"] or m.name in c["fields"]: self.fail(m,"duplicate class member")
                    c["methods"][m.name]=self.signature(m,d.name)
                elif isinstance(m,ast.Pass): pass
                else: self.fail(m,"class body permits typed fields and methods")
        visiting=set(); done=set()
        def visit(name):
            if name in done: return
            if name in visiting: self.fail(self.tree,"inheritance cycle")
            visiting.add(name); c=self.classes[name]
            own=c["fields"].copy(); methods=c["methods"].copy()
            if c["base"]:
                visit(c["base"]); b=self.classes[c["base"]]
                if set(own)&(set(b["fields"])|set(b["method_table"])) or set(methods)&set(b["fields"]):
                    self.fail(self.tree,"inherited members cannot be shadowed by fields")
                for name_,m in methods.items():
                    old=b["method_table"].get(name_)
                    if old and ([t for _,t in m["params"][1:]] != [t for _,t in old["params"][1:]] or m["return"] != old["return"]):
                        self.fail(self.tree,"incompatible method override " + name_)
                c["fields"]={**b["fields"],**own}
                c["method_table"]={**b["method_table"],**methods}
            else: c["method_table"]=methods
            visiting.remove(name); done.add(name)
        for c in self.classes: visit(c)
        if "main" in self.functions:
            sig=self.functions["main"]
            if sig["params"] or sig["return"] not in ("Int","Void"):
                self.fail(self.tree,"main requires no arguments and returns Int or Void")

    def expression(self,n,env,expected=None):
        def sub(x,t=None): return self.expression(x,env,t)
        if isinstance(n,ast.Constant):
            v=n.value
            if type(v) is bool: e=constant(v)
            elif type(v) is int and scalar(v,"Int"): e=constant(v)
            elif type(v) is str: e=node("const","Text",value=v)
            else: self.fail(n,"unsupported literal (Int is signed 64-bit)")
        elif isinstance(n,ast.Name):
            if n.id in env: e=node("var",env[n.id],name=n.id)
            elif n.id in self.functions:
                f=self.functions[n.id]
                e=node("function",("Fn",tuple(t for _,t in f["params"]),f["return"]),name=n.id)
            else: self.fail(n,"undefined name " + n.id)
        elif isinstance(n,ast.Attribute):
            a=sub(n.value); c=self.classes.get(a["type"])
            if not c or n.attr not in c["fields"]: self.fail(n,"unknown field " + n.attr)
            e=node("field",c["fields"][n.attr],base=a,name=n.attr)
        elif isinstance(n,ast.BinOp) and type(n.op) in BIN:
            a,b=sub(n.left,"Int"),sub(n.right,"Int")
            e=node("op","Int",op=BIN[type(n.op)],args=[a,b])
        elif isinstance(n,ast.UnaryOp):
            if isinstance(n.op,ast.USub) and isinstance(n.operand,ast.Constant) and type(n.operand.value) is int and scalar(-n.operand.value,"Int"):
                e=constant(-n.operand.value)
            elif isinstance(n.op,ast.USub): e=node("op","Int",op="neg",args=[sub(n.operand,"Int")])
            elif isinstance(n.op,ast.Not): e=node("op","Bool",op="not",args=[sub(n.operand,"Bool")])
            else: self.fail(n,"unsupported unary operator")
        elif isinstance(n,ast.BoolOp) and isinstance(n.op,(ast.And,ast.Or)):
            xs=[sub(x,"Bool") for x in n.values]; e=xs[0]
            for x in xs[1:]: e=node("op","Bool",op="and" if isinstance(n.op,ast.And) else "or",args=[e,x])
        elif isinstance(n,ast.Compare) and len(n.ops)==1 and type(n.ops[0]) in CMP:
            a=sub(n.left); b=sub(n.comparators[0],a["type"]); op=CMP[type(n.ops[0])]
            if a["type"] not in ("Int","Bool","Text") or (op not in ("eq","ne") and a["type"]!="Int"):
                self.fail(n,"comparison requires matching scalar operands")
            e=node("op","Bool",op=op,args=[a,b])
        elif isinstance(n,ast.IfExp):
            condition=sub(n.test,"Bool"); a=sub(n.body,expected)
            t=expected if expected is not None else a["type"]
            b=sub(n.orelse,t)
            if t=="Void": self.fail(n,"conditional value cannot be Void")
            e=node("op",t,op="if",args=[condition,a,b])
        elif isinstance(n,ast.List):
            t=expected[1] if isinstance(expected,tuple) and expected[0]=="List" else None
            if not n.elts and t is None: self.fail(n,"empty list requires a List type context")
            xs=[]
            for x in n.elts:
                a=sub(x,t); t=t if t is not None else a["type"]; xs.append(a)
                if t=="Void": self.fail(x,"list element cannot be Void")
            e=node("list",("List",t),args=xs)
        elif isinstance(n,ast.Tuple) and len(n.elts)==2:
            ts=expected[1:] if isinstance(expected,tuple) and expected[0]=="Pair" else (None,None)
            xs=[sub(x,t) for x,t in zip(n.elts,ts)]
            if any(x["type"]=="Void" for x in xs): self.fail(n,"pair element cannot be Void")
            e=node("pair",expected if isinstance(expected,tuple) and expected[0]=="Pair" else ("Pair",*(x["type"] for x in xs)),args=xs)
        elif isinstance(n,ast.Subscript):
            a=sub(n.value); t=a["type"]
            if isinstance(t,tuple) and t[0]=="List": e=node("index",t[1],base=a,index=sub(n.slice,"Int"))
            elif isinstance(t,tuple) and t[0]=="Pair" and isinstance(n.slice,ast.Constant) and type(n.slice.value) is int and n.slice.value in (0,1):
                e=node("index",t[n.slice.value+1],base=a,index=constant(n.slice.value))
            else: self.fail(n,"index requires a List or literal Pair index")
        elif isinstance(n,ast.Call): e=self.call(n,env,expected)
        else: self.fail(n,"unsupported expression " + type(n).__name__)
        if expected is not None: self.require(n,e["type"],expected)
        if e["type"]=="Void" and expected not in (None,"Void"): self.fail(n,"Void value")
        return e

    def call(self,n,env,expected):
        sub=lambda x,t=None:self.expression(x,env,t)
        if isinstance(n.func,ast.Name) and n.func.id=="hole": return self.hole(n,env)
        if n.keywords or any(isinstance(a,ast.Starred) for a in n.args): self.fail(n,"only positional arguments")
        def args(types):
            if len(n.args)!=len(types): self.fail(n,"wrong argument count")
            return [sub(x,t) for x,t in zip(n.args,types)]
        if isinstance(n.func,ast.Attribute):
            obj=sub(n.func.value); c=self.classes.get(obj["type"])
            m=c["method_table"].get(n.func.attr) if c else None
            if not m: self.fail(n,"unknown method " + n.func.attr)
            return node("method",m["return"],base=obj,name=m["name"],owner=m["owner"],args=args([t for _,t in m["params"][1:]]))
        if isinstance(n.func,ast.Name):
            name=n.func.id
            if name in self.classes:
                c=self.classes[name]
                return node("new",name,args=args(list(c["fields"].values())))
            if name=="reduce_hole": return self.reduce_hole(n,env)
            if name=="print":
                if len(n.args)!=1: self.fail(n,"print requires one argument")
                a=sub(n.args[0])
                if a["type"] not in ("Int","Bool","Text"): self.fail(n,"print requires scalar")
                return node("print","Void",args=[a])
            if name=="len":
                if len(n.args)!=1: self.fail(n,"len requires one list")
                v=sub(n.args[0]); t=v["type"]
                if not isinstance(t,tuple) or t[0]!="List": self.fail(n,"len requires List")
                return node("len","Int",args=[v])
            if name in ("map","filter","fold"):
                if len(n.args)!=(3 if name=="fold" else 2): self.fail(n,"wrong collection operation arity")
                f=sub(n.args[0]); xs=sub(n.args[1]); ft=f["type"]; xt=xs["type"]
                if not isinstance(ft,tuple) or ft[0]!="Fn" or not isinstance(xt,tuple) or xt[0]!="List": self.fail(n,"expected function and List")
                if name=="map":
                    if ft[1]!=(xt[1],): self.fail(n,"map function argument must match list element")
                    if ft[2]=="Void": self.fail(n,"cannot map Void")
                    return node("map",("List",ft[2]),args=[f,xs])
                if name=="filter":
                    if ft!=("Fn",(xt[1],),"Bool"): self.fail(n,"expected predicate")
                    return node("filter",xt,args=[f,xs])
                seed=sub(n.args[2])
                if ft!=("Fn",(seed["type"],xt[1]),seed["type"]): self.fail(n,"expected accumulator function")
                return node("fold",seed["type"],args=[f,xs,seed])
        f=sub(n.func); t=f["type"]
        if not isinstance(t,tuple) or t[0]!="Fn": self.fail(n,"expected callable")
        return node("call",t[2],callee=f,args=args(t[1]))

    def hole(self,n,env):
        if len(n.args)!=3 or not isinstance(n.args[1],ast.List): self.fail(n,"hole(Type, [inputs], examples, operators=..., constants=..., depth=...)")
        t=self.annotation(n.args[0]); args=[self.expression(x,env) for x in n.args[1].elts]
        def pure_ref(x):
            return x["kind"]=="var" or (x["kind"]=="field" and pure_ref(x["base"]))
        if t not in ("Int","Bool") or not args or any(x["type"] not in ("Int","Bool") or not pure_ref(x) for x in args):
            self.fail(n,"hole supports scalar Int/Bool variable and field inputs")
        def literal(x):
            try: return ast.literal_eval(x)
            except (ValueError,SyntaxError): self.fail(x,"expected literal synthesis specification")
        examples=literal(n.args[2])
        if not isinstance(examples,(list,tuple)) or not 1<=len(examples)<=256: self.fail(n,"expected 1..256 examples")
        for row in examples:
            if not isinstance(row,(tuple,list)) or len(row)!=2 or not isinstance(row[0],(tuple,list)) or len(row[0])!=len(args) or not scalar(row[1],t) or not all(scalar(v,a["type"]) for v,a in zip(row[0],args)):
                self.fail(n,"invalid typed synthesis example")
        opt={"operators":DEFAULT,"constants":[0,1,-1,2],"depth":4,"requires":None,"ensures":None}
        seen=set()
        for k in n.keywords:
            if k.arg not in opt or k.arg in seen: self.fail(k,"invalid or duplicate hole option")
            seen.add(k.arg); opt[k.arg]=literal(k.value)
        ops=opt["operators"]; const=opt["constants"]; depth=opt["depth"]
        if not isinstance(ops,(list,tuple)) or any(not isinstance(x,str) or x not in OPS for x in ops): self.fail(n,"unknown synthesis operator")
        if not isinstance(const,(list,tuple)) or not const or len(const)>32 or any(not scalar(x,"Int") for x in const): self.fail(n,"expected 1..32 Int constants")
        if type(depth) is not int or not 1<=depth<=12: self.fail(n,"depth must be 1..12")
        h=node("hole",t,args=args,examples=examples,operators=list(dict.fromkeys(ops)),constants=list(dict.fromkeys(const)),depth=depth,at=f"{self.filename}:{n.lineno}")
        if opt["requires"] is not None and opt["ensures"] is None: self.fail(n,"requires needs ensures")
        if opt["ensures"] is not None:
            contract_env={f"v{i}":a["type"] for i,a in enumerate(args)}
            def contract(source,env):
                if not isinstance(source,str): self.fail(n,"SMT contract must be a scalar expression string")
                try: expression=ast.parse(source,mode="eval").body
                except SyntaxError: self.fail(n,"invalid SMT contract expression")
                return self.expression(expression,env,"Bool")
            h["requires"]=contract(opt["requires"] if opt["requires"] is not None else "True",contract_env)
            h["ensures"]=contract(opt["ensures"],{**contract_env,"result":t})
        return h

    def reduce_hole(self,n,env):
        if len(n.args)!=2 or n.keywords: self.fail(n,"reduce_hole(xs, [([values], expected), ...])")
        xs=self.expression(n.args[0],env,("List","Int"))
        try: rows=ast.literal_eval(n.args[1])
        except (ValueError,SyntaxError): self.fail(n,"expected literal reduction examples")
        if not isinstance(rows,(list,tuple)) or not 1<=len(rows)<=256: self.fail(n,"expected 1..256 examples")
        for row in rows:
            if (not isinstance(row,(list,tuple)) or len(row)!=2 or
                not isinstance(row[0],(list,tuple)) or len(row[0])>10000 or
                not scalar(row[1],"Int") or abs(row[1])>10**14 or
                any(not scalar(v,"Int") or abs(v)>100000 for v in row[0])):
                self.fail(n,"invalid LibSynth reduction example")
        return node("reduce_hole","Int",args=[xs],examples=rows,at=f"{self.filename}:{n.lineno}")

    def synthbody(self,f,sig):
        d=f.decorator_list[0]
        if len(f.body)!=1 or not isinstance(f.body[0],ast.Pass):
            self.fail(f,"@synthesize requires a pass-only body")
        if len(d.args)!=1: self.fail(d,"@synthesize requires example rows as its first argument")
        options={}
        for k in d.keywords:
            if k.arg not in {"strategy","inputs","field","operators","constants","depth","requires","ensures"} or k.arg in options:
                self.fail(k,"invalid synthesis decorator option")
            options[k.arg]=k.value
        def lit(name,default=None):
            if name not in options: return default
            try: return ast.literal_eval(options[name])
            except (ValueError,SyntaxError): self.fail(d,"synthesis options must be literal")
        strategy=lit("strategy","expression")
        env=dict(sig["params"]); ret=sig["return"]
        default_inputs=[n for n,_ in sig["params"] if n!="self"]
        if sig["owner"]:
            default_inputs=[f"self.{n}" for n in self.classes[sig["owner"]]["fields"]]+default_inputs
        selected=lit("inputs",default_inputs)
        if not isinstance(selected,(list,tuple)) or not all(isinstance(x,str) for x in selected): self.fail(d,"inputs must be names or self fields")
        try: inputs=[ast.parse(x,mode="eval").body for x in selected]
        except SyntaxError: self.fail(d,"invalid synthesis input")
        if strategy=="reduction":
            if len(inputs)!=1 or ret!="Int" or set(options)-{"strategy","inputs"}: self.fail(d,"reduction requires one List[Int] input and Int result")
            call=ast.Call(func=ast.Name(id="reduce_hole"),args=[inputs[0],d.args[0]],keywords=[])
            ast.copy_location(call,d)
            return [{"kind":"return","value":self.reduce_hole(call,env)}]
        if strategy not in ("expression","update"): self.fail(d,"unknown synthesis strategy")
        if ret not in ("Int","Bool"): self.fail(d,"synthesized body requires scalar result")
        call=ast.Call(func=ast.Name(id="hole"),args=[ast.Name(id=ret),ast.List(elts=inputs),d.args[0]],
                      keywords=[ast.keyword(arg=k,value=v) for k,v in options.items() if k in {"operators","constants","depth","requires","ensures"}])
        ast.copy_location(call,d)
        h=self.hole(call,env)
        if strategy=="expression":
            if "field" in options: self.fail(d,"field is only valid for update synthesis")
            return [{"kind":"return","value":h}]
        field=lit("field")
        if not sig["owner"] or not isinstance(field,str) or field not in self.classes[sig["owner"]]["fields"]: self.fail(d,"update requires a declared self field")
        self.require(d,self.classes[sig["owner"]]["fields"][field],ret)
        dst=node("field",ret,base=node("var",sig["owner"],name="self"),name=field)
        return [{"kind":"set","target":dst,"value":h},{"kind":"return","value":dst}]

    def target(self,n,env):
        if isinstance(n,ast.Name):
            if n.id not in env or n.id=="self": self.fail(n,"assignment requires a declared mutable local")
            return node("var",env[n.id],name=n.id)
        if isinstance(n,ast.Attribute): return self.expression(n,env)
        self.fail(n,"assignment target must be a local or object field")

    def block(self,body,env,loop=False):
        out=[]; returned=False
        for s in body:
            if returned: self.fail(s,"unreachable statement")
            sub=lambda n,t=None:self.expression(n,env,t)
            if isinstance(s,ast.AnnAssign) and isinstance(s.target,ast.Name) and s.value is not None:
                name=s.target.id; self.check_name(s,name)
                if name in env or name in self.functions or name in self.classes: self.fail(s,"duplicate or shadowing local")
                t=self.annotation(s.annotation); v=sub(s.value,t); env[name]=t
                out.append({"kind":"let","name":name,"type":t,"value":v})
            elif isinstance(s,ast.Assign) and len(s.targets)==1:
                dst=self.target(s.targets[0],env); out.append({"kind":"set","target":dst,"value":sub(s.value,dst["type"])})
            elif isinstance(s,ast.AugAssign) and type(s.op) in BIN:
                dst=self.target(s.target,env); self.require(s,dst["type"],"Int")
                if dst["kind"]!="var": self.fail(s,"augmented assignment requires local; use explicit field assignment")
                out.append({"kind":"set","target":dst,"value":node("op","Int",op=BIN[type(s.op)],args=[dst,sub(s.value,"Int")])})
            elif isinstance(s,ast.Return):
                t=self.current["return"]
                if s.value is None:
                    self.require(s,"Void",t); value=None
                else:
                    if t=="Void": self.fail(s,"Void function returns no value")
                    value=sub(s.value,t)
                out.append({"kind":"return","value":value}); returned=True
            elif isinstance(s,ast.If):
                test=sub(s.test,"Bool"); yes,r1=self.block(s.body,env.copy(),loop); no,r2=self.block(s.orelse,env.copy(),loop)
                out.append({"kind":"if","test":test,"then":yes,"else":no}); returned=r1 and r2
            elif isinstance(s,ast.While) and not s.orelse:
                test=sub(s.test,"Bool"); b,_=self.block(s.body,env.copy(),True)
                out.append({"kind":"while","test":test,"body":b})
            elif isinstance(s,ast.For) and isinstance(s.target,ast.Name) and not s.orelse:
                name=s.target.id; self.check_name(s,name)
                if name in env or name in self.functions or name in self.classes: self.fail(s,"loop variable must be fresh")
                it=s.iter
                if isinstance(it,ast.Call) and isinstance(it.func,ast.Name) and it.func.id=="range" and not it.keywords and len(it.args) in (1,2):
                    bounds=[sub(x,"Int") for x in it.args]; bounds=([constant(0)]+bounds) if len(bounds)==1 else bounds
                    t="Int"; s_ir={"kind":"range","bounds":bounds}
                else:
                    xs=sub(it); t=xs["type"]
                    if not isinstance(t,tuple) or t[0]!="List": self.fail(s,"for expects range or List")
                    t=t[1]; s_ir={"kind":"for","iter":xs}
                b,_=self.block(s.body,{**env,name:t},True)
                out.append({**s_ir,"name":name,"type":t,"body":b})
            elif isinstance(s,ast.Assert):
                msg="contract failed" if s.msg is None else (s.msg.value if isinstance(s.msg,ast.Constant) and isinstance(s.msg.value,str) else None)
                if msg is None: self.fail(s,"assert message must be literal Text")
                out.append({"kind":"assert","test":sub(s.test,"Bool"),"message":msg})
            elif isinstance(s,ast.Expr): out.append({"kind":"expr","value":sub(s.value)})
            elif isinstance(s,(ast.Break,ast.Continue)) and loop: out.append({"kind":"break" if isinstance(s,ast.Break) else "continue"})
            elif isinstance(s,ast.Pass): out.append({"kind":"pass"})
            else: self.fail(s,"unsupported statement " + type(s).__name__)
        return out,returned

    def body(self,f,sig):
        self.current=sig
        if f.decorator_list:
            return {**sig,"body":self.synthbody(f,sig)}
        body,returns=self.block(f.body,dict(sig["params"]))
        if sig["return"]!="Void" and not returns: self.fail(f,"not all paths return a value")
        return {**sig,"body":body}

    def compile(self):
        self.collect()
        funcs=[]; classes=[]
        for d in self.tree.body:
            if isinstance(d,ast.FunctionDef): funcs.append(self.body(d,self.functions[d.name]))
            else:
                c=self.classes[d.name]
                classes.append({"name":c["name"],"fields":list(c["fields"].items()),"base":c["base"],
                    "methods":[self.body(m,c["methods"][m.name]) for m in d.body if isinstance(m,ast.FunctionDef)]})
        # Base classes precede derived classes for generation.
        ordered=[]
        while classes:
            for c in classes[:]:
                if not c["base"] or any(x["name"]==c["base"] for x in ordered):
                    ordered.append(c); classes.remove(c)
        return {"dialect":"demiurge.structured.v1","functions":funcs,"classes":ordered}

def resolve(ir,budget):
    ir=copy.deepcopy(ir); witnesses=[]
    def walk(x):
        nonlocal budget
        if isinstance(x,dict):
            if x.get("kind") in ("hole","reduce_hole"):
                x={**x,"args":[walk(a) for a in x["args"]]}
                result,trace=(solve if x["kind"]=="hole" else reduce_solve)(x,budget)
                budget-=trace["work"]
                witnesses.append({"at":x["at"],**trace})
                return result
            return {k:walk(v) for k,v in x.items()}
        if isinstance(x,list): return [walk(v) for v in x]
        return x
    return {**walk(ir),"witnesses":witnesses,"budget_remaining":budget}

def effects(ir):
    """Conservative transitive effects; never discard user statements."""
    funcs=ir["functions"]+[m for c in ir["classes"] for m in c["methods"]]
    names={(f["owner"],f["name"]):f for f in funcs}
    table={k:set() for k in names}; deps={k:set() for k in names}
    def visit(x, key):
        if isinstance(x,dict):
            kind=x.get("kind")
            if kind=="print": table[key].add("io")
            if kind in ("assert","guard"): table[key].add("contract")
            if kind=="set" and x["target"]["kind"]=="field": table[key].add("mutation")
            if kind=="new": table[key].add("allocation")
            if kind=="call":
                if x["callee"]["kind"]=="function": deps[key].add((None,x["callee"]["name"]))
                else: table[key].add("indirect")
            if kind=="method": table[key].add("indirect")
            if kind in ("fold","filter","map"): table[key].add("indirect")
            for y in x.values(): visit(y,key)
        elif isinstance(x,(list,tuple)):
            for y in x: visit(y,key)
    for k,f in names.items(): visit(f["body"],k)
    changed=True
    while changed:
        changed=False
        for k in names:
            n=set().union(table[k],*(table[d] for d in deps[k]))
            if n!=table[k]: table[k]=n; changed=True
    for k,f in names.items(): f["effects"]=sorted(table[k])
    return ir

def main():
    request=json.load(sys.stdin); source=request["source"]; target=request["target"]
    try:
        # A CCAMR profile chooses a verified lowerer and executable/library mode.
        sdk=Path(__file__).resolve().parents[1]/"SDK"
        sys.path.insert(0,str(sdk))
        profile=request.get("profile"); entry=True
        if profile:
            from demiurge import native
            p=Path(profile)
            if not p.is_file() and p.name==profile:
                p=sdk.parent/"profiles"/"output"/(profile+".lua")
            descriptor=json.loads(native("script",p.read_text(encoding="utf8")))
            if (not isinstance(descriptor,dict) or set(descriptor)!={"target","entry"} or
                not isinstance(descriptor["target"],str) or type(descriptor["entry"]) is not bool):
                raise CompileError("output profile must return JSON {target, entry}")
            target=descriptor["target"]; entry=descriptor["entry"]
        plugins=request.get("plugins",[])
        if plugins:
            from extensions import process
            extension_request={"action":"prepare","key":"","payload":None,"spec":"","plugins":plugins}
            manifest=json.loads(process(extension_request))
            if manifest["libraries"] or manifest["synthesis"]:
                raise CompileError("structured plugins currently register backends only")
            reserved={"ast","hir","mir","lir","check","sygus","python","c11","native","ccamr","mlvm","semantic","schedule","smtlib2"}
            if reserved.intersection(manifest["backends"]): raise CompileError("reserved target")
        else: manifest={"backends":[]}
        frontend=Frontend(source,request["path"])
        if target=="ast": return json.dumps({"ast":ast.dump(frontend.tree,include_attributes=True)},indent=2)
        ir=frontend.compile()
        if target=="hir": return json.dumps(ir,indent=2,ensure_ascii=False)
        if target=="sygus":
            from structured_synth import problem
            queries=[]
            def collect(x):
                if isinstance(x,dict):
                    if x.get("kind")=="hole": queries.append(problem(x))
                    else:
                        for v in x.values(): collect(v)
                elif isinstance(x,list):
                    for y in x: collect(y)
            collect(ir)
            return "\n".join(queries)
        ir=effects(resolve(ir,request["budget"]))
        if target in ("mir","lir"): return json.dumps(ir,indent=2,ensure_ascii=False)
        if target=="smtlib2":
            return "\n(reset)\n".join(w["verification_query"] for w in ir["witnesses"] if "verification_query" in w)
        if target in manifest["backends"]:
            # The same CCAMR/Python backend registration protocol receives typed structured LIR.
            return process({**extension_request,"action":"backends","key":target,"payload":json.loads(json.dumps(ir))})
        if target in ("python","check"):
            from structured_python import generate
            result=generate(ir,entry=entry); compile(result,"<demiurge>","exec")
            return "" if target=="check" else result
        if target in ("c11","native"):
            from structured_c import generate
            code=generate(ir)
            if target=="c11":
                return ("#define DEMIURGE_MAIN\n" if profile and entry else "")+code
            if not entry or not any(f["name"]=="main" for f in ir["functions"]):
                raise CompileError("native executable requires main()")
            import os, tempfile
            with tempfile.TemporaryDirectory() as folder:
                p=Path(folder)/"program"
                r=subprocess.run([os.environ.get("CC","cc"),"-std=c11","-pedantic-errors","-O2",
                    "-DDEMIURGE_MAIN","-x","c","-","-o",str(p)],input=code,text=True,capture_output=True,timeout=60)
                if r.returncode: raise CompileError("native C11 compilation failed: "+r.stderr)
                return p.read_bytes()
        if target in ("ccamr","mlvm","semantic","schedule"):
            from structured_ccamr import generate
            if target == "ccamr": return generate(ir,entry=False)
            if not entry: raise CompileError("MLVM launcher requires an executable profile")
            source=generate(ir,entry=True)
            if target == "schedule": return source
            sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"SDK"))
            from demiurge import native
            encoded=native("compile",source)
            if target=="semantic": return json.dumps({"dialect":ir["dialect"],"format":"ccamr-ir","encoding":"hex","bytes":encoded})
            runner=Path(__file__).resolve().parents[1]/"build/demirun"
            if not runner.is_file(): raise CompileError("run make to build demirun")
            if any(c.isspace() for c in str(runner)): raise CompileError("MLVM launcher build path may not contain whitespace")
            return "#!"+str(runner)+"\n"+encoded+"\n"
        raise CompileError("unknown structured target " + target)
    except (ValueError,TypeError,SyntaxError,TimeoutError,OSError,subprocess.TimeoutExpired) as e:
        sys.exit("Demiurge structured: "+str(e))

if __name__=="__main__":
    result=main()
    sys.stdout.buffer.write(result if isinstance(result,bytes) else result.encode("utf-8"))
