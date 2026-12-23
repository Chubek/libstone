"""Direct CCAMR lowering for structured programs, executable by MLVM.

Expressions are scheduled into temporaries so call ordering and short circuit
behavior agree with Python and C11. No Python operator dispatcher is needed.
"""
RUNTIME = r'''
local min,max=math.mininteger,math.maxinteger
local function dm_int(x)
    assert(math.type(x)=="integer","expected Int")
    return x
end
local function dm_add(a,b)
    assert(not ((b>0 and a>max-b) or (b<0 and a<min-b)),"Int overflow")
    return dm_int(a+b)
end
local function dm_sub(a,b)
    assert(not ((b<0 and a>max+b) or (b>0 and a<min+b)),"Int overflow")
    return dm_int(a-b)
end
local function dm_neg(a)
    assert(a~=min,"Int overflow"); return -a
end
local function dm_mul(a,b)
    if a==0 or b==0 then return 0 end
    assert(not ((a==min and b==-1) or (b==min and a==-1)),"Int overflow")
    local r=dm_int(a*b)
    assert(r//b==a,"Int overflow")
    return r
end
local function dm_div(a,b)
    assert(b~=0,"division by zero")
    assert(not (a==min and b==-1),"Int overflow")
    return a//b
end
local function dm_mod(a,b)
    assert(b~=0,"division by zero")
    if a==min and b==-1 then return 0 end
    return a%b
end
local function dm_index(xs,i)
    if i<0 then i=i+#xs end
    assert(i>=0 and i<#xs,"index out of range")
    return xs[i+1]
end
'''
def name(n): return "u_"+n
def string(s):
    return '"'+''.join(f"\\{b:03}" for b in s.encode("utf8"))+'"'
def integer(n): return "math.mininteger" if n==-(1<<63) else str(n)

class Generator:
    def __init__(self,ir):
        self.ir=ir; self.lines=[RUNTIME]; self.indent=0; self.seq=0; self.loops=[]
    def line(self,s): self.lines.append("    "*self.indent+s)
    def fresh(self): self.seq+=1; return "dm_t"+str(self.seq)
    def temp(self,e=None):
        v=self.fresh(); self.line("local "+v+(" = "+e if e is not None else "")); return v
    def open(self,s): self.line(s); self.indent+=1
    def close(self,s="end"): self.indent-=1; self.line(s)
    def address(self,e):
        if e["kind"]=="var": return name(e["name"])
        if e["kind"]=="field": return self.expr(e["base"])+"."+name(e["name"])
        raise ValueError("invalid CCAMR lvalue")
    def expr(self,e):
        k=e["kind"]
        if k=="guard":
            test=self.expr(e["test"]); self.line(f'assert({test},"synthesis precondition failed")'); return self.expr(e["value"])
        if k=="const":
            t=e["type"]; v=e["value"]
            return self.temp(integer(v) if t=="Int" else ("true" if v else "false") if t=="Bool" else string(v))
        if k in ("var","function"): return self.temp(name(e["name"]))
        if k=="field": return self.temp(self.address(e))
        if k=="op":
            op=e["op"]
            if op in ("if","if_bool","and","or"):
                cond=self.expr(e["args"][0]); v=self.temp()
                self.open("if "+cond+" then")
                yes=self.expr(e["args"][1]) if op!="or" else "true"; self.line(v+" = "+yes)
                self.close("else"); self.indent+=1
                no=self.expr(e["args"][2]) if op in ("if","if_bool") else "false" if op=="and" else self.expr(e["args"][1])
                self.line(v+" = "+no); self.close(); return v
            a=[self.expr(x) for x in e["args"]]
            if op in ("add","sub","mul","div","mod","neg"): return self.temp(f"dm_{op}({', '.join(a)})")
            if op=="not": return self.temp("not "+a[0])
            return self.temp(a[0]+" "+{"eq":"==","ne":"~=","lt":"<","le":"<=","gt":">","ge":">="}[op]+" "+a[1])
        if k in ("method","call"):
            f=self.expr(e["callee"]) if k=="call" else self.expr(e["base"])+":"+name(e["name"])
            a=[self.expr(x) for x in e["args"]]
            return self.temp(f+"("+", ".join(a)+")")
        a=[self.expr(x) for x in e.get("args",[])]
        if k=="new": return self.temp(name(e["type"])+".dm_new("+", ".join(a)+")")
        if k=="print": self.line("dm_print("+a[0]+")"); return "nil"
        if k in ("list","pair"): return self.temp("{"+", ".join(a)+"}")
        if k=="index": return self.temp("dm_index("+self.expr(e["base"])+", "+self.expr(e["index"])+")")
        if k=="len": return self.temp("#"+a[0])
        if k=="reduction":
            xs=a[0]; i=self.fresh(); v=self.temp("0")
            self.open(f"for {i}=1,#{xs} do")
            x=self.temp(f"{xs}[{i}]")
            pred=("true",f"{x}>0",f"{x}<0",f"{x}%2==0",f"{x}%2~=0")[e["filter"]]
            self.open("if "+pred+" then")
            if e["fold"]: y="1"
            elif e["map"]==2:
                y=self.temp(x); self.line(f"if {x}<0 then {y}=dm_neg({x}) end")
            else: y=(x,f"dm_mul({x},{x})",x,f"dm_neg({x})")[e["map"]]
            self.line(f"{v}=dm_add({v},{y})"); self.close(); self.close(); return v
        if k in ("map","filter","fold"):
            f,xs=a[:2]; i=self.fresh(); v=self.temp(a[2] if k=="fold" else "{}")
            self.open(f"for {i}=1,#{xs} do")
            item=f"{xs}[{i}]"
            if k=="fold": self.line(f"{v} = {f}({v}, {item})")
            elif k=="map": self.line(f"{v}[#{v}+1] = {f}({item})")
            else: self.line(f"if {f}({item}) then {v}[#{v}+1] = {item} end")
            self.close(); return v
        raise ValueError("unlowered CCAMR expression "+k)
    def loop(self,body):
        label=self.fresh(); self.loops.append(label)
        self.open("do"); self.block(body); self.close(); self.line("::"+label+"::")
        self.loops.pop()
    def block(self,body):
        for s in body:
            k=s["kind"]
            if k=="let":
                v=self.expr(s["value"]); self.line(f"local {name(s['name'])} = {v}")
            elif k=="set":
                v=self.expr(s["value"]); dst=self.address(s["target"]); self.line(dst+" = "+v)
            elif k=="expr": self.expr(s["value"])
            elif k=="return":
                v=self.expr(s["value"]) if s["value"] else "nil"; self.line("return "+v)
            elif k=="assert":
                v=self.expr(s["test"]); self.line(f"assert({v}, {string(s['message'])})")
            elif k=="if":
                v=self.expr(s["test"]); self.open("if "+v+" then"); self.block(s["then"])
                if s["else"]: self.close("else"); self.indent+=1; self.block(s["else"])
                self.close()
            elif k=="while":
                self.open("while true do"); v=self.expr(s["test"]); self.line("if not "+v+" then break end"); self.loop(s["body"]); self.close()
            elif k=="range":
                a,b=[self.expr(x) for x in s["bounds"]]; it=self.temp(a)
                self.open(f"while {it} < {b} do")
                self.line(f"local {name(s['name'])} = {it}"); self.line(f"{it} = dm_add({it},1)")
                self.loop(s["body"]); self.close()
            elif k=="for":
                xs=self.expr(s["iter"]); i=self.fresh()
                self.open(f"for {i}=1,#{xs} do"); self.line(f"local {name(s['name'])} = {xs}[{i}]")
                self.loop(s["body"]); self.close()
            elif k=="break": self.line("break")
            elif k=="continue": self.line("goto "+self.loops[-1])
            elif k=="pass": self.line("do end")
            else: raise ValueError("unlowered CCAMR statement "+k)
    def function(self,f):
        target=name(f["name"]) if not f["owner"] else name(f["owner"])+"."+name(f["name"])
        self.open(target+" = function("+", ".join(name(n) for n,_ in f["params"])+")")
        self.block(f["body"]); self.close()
    def generate(self,entry):
        if entry:
            self.lines.append("local function dm_print(x) local s=tostring(x) for i=1,#s do dispatch(-5,string.byte(s,i)) end dispatch(-5,10) end")
        else:
            self.lines.append("local function dm_print(x) print(x) end")
        for f in self.ir["functions"]: self.line("local "+name(f["name"]))
        for c in self.ir["classes"]:
            q=name(c["name"]); self.line("local "+q+" = {}"); self.line(q+".__index = "+q)
            if c["base"]: self.line(f"setmetatable({q}, {{__index={name(c['base'])}}})")
            self.open(q+".dm_new = function("+", ".join(name(n) for n,_ in c["fields"])+")")
            self.line("return setmetatable({"+", ".join(name(n)+"="+name(n) for n,_ in c["fields"])+"}, "+q+")"); self.close()
        for c in self.ir["classes"]:
            for f in c["methods"]: self.function(f)
        for f in self.ir["functions"]: self.function(f)
        main=next((x for x in self.ir["functions"] if x["name"]=="main"),None)
        if entry:
            if not main: raise ValueError("MLVM launcher requires main()")
            self.line("local dm_status = "+name("main")+"()")
            self.line("dispatch(-4, dm_status or 0)")
            self.line("return 0")
        else:
            self.line("return {"+", ".join("["+string(f["name"])+"]="+name(f["name"]) for f in self.ir["functions"])+"}")
        return "\n".join(self.lines)+"\n"

def generate(ir,entry=False): return Generator(ir).generate(entry)
