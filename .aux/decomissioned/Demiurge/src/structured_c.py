"""Portable C11 lowering of typed structured IR, including ordered evaluation."""
import json

RUNTIME = r'''
#include <stdint.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>

static void dm_fail(const char *msg) { fprintf(stderr, "Demiurge: %s\n", msg); exit(1); }
static int64_t dm_add(int64_t a, int64_t b) {
    if ((b > 0 && a > INT64_MAX-b) || (b < 0 && a < INT64_MIN-b)) dm_fail("Int overflow");
    return a+b;
}
static int64_t dm_sub(int64_t a, int64_t b) {
    if ((b < 0 && a > INT64_MAX+b) || (b > 0 && a < INT64_MIN+b)) dm_fail("Int overflow");
    return a-b;
}
static int64_t dm_mul(int64_t a, int64_t b) {
    if (a > 0 ? (b > 0 ? a > INT64_MAX/b : b < INT64_MIN/a)
              : (a < 0 ? (b > 0 ? a < INT64_MIN/b : b < 0 && a < INT64_MAX/b) : false))
        dm_fail("Int overflow");
    return a*b;
}
static int64_t dm_neg(int64_t a) { if (a==INT64_MIN) dm_fail("Int overflow"); return -a; }
static int64_t dm_div(int64_t a, int64_t b) {
    if (!b) dm_fail("division by zero");
    if (a==INT64_MIN && b==-1) dm_fail("Int overflow");
    int64_t q=a/b, r=a%b;
    return q-((r!=0)&&((r<0)!=(b<0)));
}
static int64_t dm_mod(int64_t a, int64_t b) {
    if (!b) dm_fail("division by zero");
    if (a==INT64_MIN && b==-1) return 0;
    int64_t r=a%b;
    return r+((r!=0)&&((r<0)!=(b<0)) ? b : 0);
}
typedef void (*dm_method_pointer)(void);
typedef struct { void *data; const dm_method_pointer *vtable; } dm_object;
typedef struct dm_allocation { void *p; struct dm_allocation *next; } dm_allocation;
static _Thread_local dm_allocation *dm_allocations;
static void *dm_alloc(size_t count, size_t width) {
    if (width && count>SIZE_MAX/width) dm_fail("allocation overflow");
    void *p=calloc(count ? count : 1,width ? width : 1);
    dm_allocation *entry=malloc(sizeof *entry);
    if (!p || !entry) { free(p); free(entry); dm_fail("allocation failed"); }
    entry->p=p; entry->next=dm_allocations; dm_allocations=entry; return p;
}
void demiurge_release_all(void) {
    while(dm_allocations) {
        dm_allocation *entry=dm_allocations;
        dm_allocations=entry->next; free(entry->p); free(entry);
    }
}
static size_t dm_index(size_t n, int64_t i) {
    if (i<0) {
        if (n>INT64_MAX || i < -(int64_t)n) dm_fail("index out of range");
        i+=(int64_t)n;
    }
    if (i<0 || (uint64_t)i>=n) dm_fail("index out of range");
    return (size_t)i;
}
'''

def name(s): return "u_"+s
def fn(n,owner=None): return "dm_method_"+str(len(owner))+"_"+owner+"_"+n if owner else "dm_function_"+n
def cl(n): return "dm_class_"+n
def string(s):
    if "\0" in s: raise ValueError("C11 Text cannot contain embedded NUL")
    return '"'+''.join(chr(b) if 32<=b<=126 and b not in (34,92,63) else f"\\{b:03o}" for b in s.encode("utf8"))+'"'
def integer(n):
    if n==-(1<<63): return "INT64_MIN"
    if n<0: return f"(-INT64_C({-n}))"
    return f"INT64_C({n})"

class Generator:
    def __init__(self,ir):
        self.ir=ir; self.types={}; self.typedefs=[]; self.out=[]; self.indent=0; self.seq=0
        self.classes={c["name"]:c for c in ir["classes"]}
        self.slots={n:i for i,n in enumerate(sorted({m["name"] for c in ir["classes"] for m in c["methods"]}))}
        self.methods={}
        for c in ir["classes"]:
            inherited=self.methods.get(c["base"],{})
            self.methods[c["name"]]={**inherited,**{m["name"]:m for m in c["methods"]}}

    def ctype(self,t):
        if isinstance(t,str):
            if t in ("Int","Bool","Text","Void"): return {"Int":"int64_t","Bool":"bool","Text":"const char *","Void":"void"}[t]
            if t in self.classes: return "dm_object *"
            raise ValueError("unknown C11 type "+t)
        if t in self.types: return self.types[t]
        tag=f"dm_type_{len(self.types)}"; self.types[t]=tag
        if t[0]=="Fn":
            args=", ".join(self.ctype(a) for a in t[1]) or "void"; ret=self.ctype(t[2])
            self.typedefs.append(f"typedef {ret} (*{tag})({args});")
        elif t[0]=="List":
            item=self.ctype(t[1]); self.typedefs.append(f"typedef struct {{ size_t len; {item} *data; }} {tag};")
        elif t[0]=="Pair":
            a,b=map(self.ctype,t[1:]); self.typedefs.append(f"typedef struct {{ {a} a; {b} b; }} {tag};")
        else: raise ValueError("unsupported C11 type")
        return tag

    def line(self,text): self.out.append("    "*self.indent+text)
    def fresh(self): self.seq+=1; return "dm_tmp_"+str(self.seq)
    def temp(self,t,value=None):
        if t=="Void":
            if value is not None: self.line(value+";")
            return ""
        v=self.fresh(); self.line(self.ctype(t)+" "+v+(" = "+value if value is not None else "")+";")
        return v
    def open(self,s): self.line(s+" {"); self.indent+=1
    def close(self): self.indent-=1; self.line("}")

    def field_path(self,owner,field):
        c=self.classes[owner]
        if c["base"] and field in dict(self.classes[c["base"]]["fields"]):
            return "dm_base."+self.field_path(c["base"],field)
        return name(field)
    def address(self,e):
        if e["kind"]=="var": return name(e["name"])
        if e["kind"]=="field":
            obj=self.expr(e["base"]); owner=e["base"]["type"]
            return f"(({cl(owner)} *){obj}->data)->"+self.field_path(owner,e["name"])
        raise ValueError("not a native lvalue")

    def expr(self,e):
        k=e["kind"]; t=e["type"]
        if k=="guard":
            test=self.expr(e["test"]); self.line(f'if (!{test}) dm_fail("synthesis precondition failed");'); return self.expr(e["value"])
        if k=="const":
            val=e["value"]
            return self.temp(t,integer(val) if t=="Int" else ("true" if val else "false") if t=="Bool" else string(val))
        if k=="var": return self.temp(t,name(e["name"]))
        if k=="function": return self.temp(t,fn(e["name"]))
        if k=="field": return self.temp(t,self.address(e))
        if k=="op":
            op=e["op"]
            if op in ("if","if_bool","and","or"):
                cond=self.expr(e["args"][0]); v=self.temp(t)
                self.open("if ("+cond+")")
                yes=self.expr(e["args"][1]) if op!="or" else "true"; self.line(v+" = "+yes+";")
                self.close(); self.open("else")
                no=self.expr(e["args"][2]) if op in ("if","if_bool") else "false" if op=="and" else self.expr(e["args"][1])
                self.line(v+" = "+no+";"); self.close(); return v
            a=[self.expr(x) for x in e["args"]]
            if op in ("add","sub","mul","div","mod","neg"): return self.temp(t,f"dm_{op}({', '.join(a)})")
            if op=="not": return self.temp(t,"!"+a[0])
            sym={"eq":"==","ne":"!=","lt":"<","le":"<=","gt":">","ge":">="}[op]
            if e["args"][0]["type"]=="Text": return self.temp(t,f"strcmp({a[0]}, {a[1]}) {sym} 0")
            return self.temp(t,f"{a[0]} {sym} {a[1]}")
        if k in ("call","method"):
            if k=="call":
                f=self.expr(e["callee"]); a=[]
            else:
                obj=self.expr(e["base"]); a=[obj]
                sig=self.methods[e["base"]["type"]][e["name"]]
                types=", ".join(self.ctype(typ) for _,typ in sig["params"])
                f=f"(({self.ctype(t)} (*)({types})){obj}->vtable[{self.slots[e['name']]}])"
            a.extend(self.expr(x) for x in e["args"])
            return self.temp(t,f"{f}({', '.join(a)})")
        a=[self.expr(x) for x in e.get("args",[])]
        if k=="new": return self.temp(t,"dm_new_"+t+"("+", ".join(a)+")")
        if k=="print":
            typ=e["args"][0]["type"]
            if typ=="Int": self.line(f'printf("%" PRId64 "\\n", {a[0]});')
            elif typ=="Bool": self.line(f'puts({a[0]} ? "true" : "false");')
            else: self.line(f"puts({a[0]});")
            return ""
        if k=="list":
            v=self.temp(t,f"({self.ctype(t)}){{{len(a)}, dm_alloc({len(a)}, sizeof({self.ctype(t[1])}))}}")
            for i,x in enumerate(a): self.line(f"{v}.data[{i}] = {x};")
            return v
        if k=="pair": return self.temp(t,f"({self.ctype(t)}){{{', '.join(a)}}}")
        if k=="index":
            x=self.expr(e["base"]); i=self.expr(e["index"])
            if e["base"]["type"][0]=="Pair": return self.temp(t,x+"."+("a" if e["index"]["value"]==0 else "b"))
            return self.temp(t,f"{x}.data[dm_index({x}.len, {i})]")
        if k=="len":
            self.line(f'if ({a[0]}.len > INT64_MAX) dm_fail("length overflow");')
            return self.temp(t,f"(int64_t){a[0]}.len")
        if k=="reduction":
            xs=a[0]; i=self.fresh(); v=self.temp(t,"0")
            self.open(f"for (size_t {i}=0; {i}<{xs}.len; ++{i})")
            x=self.temp("Int",f"{xs}.data[{i}]")
            pred=("true",f"{x}>0",f"{x}<0",f"{x}%2==0",f"{x}%2!=0")[e["filter"]]
            self.open("if ("+pred+")")
            y="1" if e["fold"] else (x,f"dm_mul({x},{x})",f"({x}<0 ? dm_neg({x}) : {x})",f"dm_neg({x})")[e["map"]]
            self.line(f"{v}=dm_add({v},{y});")
            self.close(); self.close(); return v
        if k in ("map","filter","fold"):
            f,xs=a[:2]; i=self.fresh()
            if k=="fold": v=self.temp(t,a[2])
            else: v=self.temp(t,f"({self.ctype(t)}){{0, dm_alloc({xs}.len, sizeof({self.ctype(t[1])}))}}")
            self.open(f"for (size_t {i}=0; {i}<{xs}.len; ++{i})")
            item=f"{xs}.data[{i}]"
            if k=="fold": self.line(f"{v} = {f}({v}, {item});")
            elif k=="map": self.line(f"{v}.data[{v}.len++] = {f}({item});")
            else: self.line(f"if ({f}({item})) {v}.data[{v}.len++] = {item};")
            self.close(); return v
        raise ValueError("unsupported C11 expression "+k)

    def block(self,body):
        for s in body:
            k=s["kind"]
            if k=="let":
                v=self.expr(s["value"]); self.line(f"{self.ctype(s['type'])} {name(s['name'])} = {v};")
            elif k=="set":
                # Language assignment evaluates RHS first, then target.
                v=self.expr(s["value"]); dst=self.address(s["target"]); self.line(dst+" = "+v+";")
            elif k=="expr":
                v=self.expr(s["value"])
                if v: self.line("(void)"+v+";")
            elif k=="return":
                v=self.expr(s["value"]) if s["value"] else ""; self.line("return"+(" "+v if v else "")+";")
            elif k=="assert":
                v=self.expr(s["test"]); self.line(f"if (!{v}) dm_fail({string(s['message'])});")
            elif k=="if":
                v=self.expr(s["test"]); self.open("if ("+v+")"); self.block(s["then"]); self.close()
                if s["else"]: self.open("else"); self.block(s["else"]); self.close()
            elif k=="while":
                self.open("while (true)"); v=self.expr(s["test"]); self.line(f"if (!{v}) break;"); self.block(s["body"]); self.close()
            elif k=="range":
                a,b=[self.expr(v) for v in s["bounds"]]; i=self.fresh(); local=name(s["name"])
                self.open(f"for (int64_t {i}={a}; {i}<{b}; ++{i})")
                self.line(f"int64_t {local} = {i};"); self.block(s["body"]); self.close()
            elif k=="for":
                xs=self.expr(s["iter"]); i=self.fresh(); self.open(f"for (size_t {i}=0; {i}<{xs}.len; ++{i})")
                self.line(f"{self.ctype(s['type'])} {name(s['name'])} = {xs}.data[{i}];")
                self.block(s["body"]); self.close()
            elif k in ("break","continue"): self.line(k+";")
            elif k=="pass": self.line(";")
            else: raise ValueError("unsupported C11 statement "+k)

    def signature(self,f):
        args=", ".join(self.ctype(t)+" "+name(n) for n,t in f["params"]) or "void"
        return f"{self.ctype(f['return'])} {fn(f['name'],f['owner'])}({args})"

    def generate(self):
        classes=self.ir["classes"]; funcs=self.ir["functions"]+[m for c in classes for m in c["methods"]]
        for c in classes:
            self.open("struct "+cl(c["name"]))
            inherited=dict(self.classes[c["base"]]["fields"]) if c["base"] else {}
            if c["base"]: self.line(cl(c["base"])+" dm_base;")
            for n,t in c["fields"]:
                if n not in inherited: self.line(self.ctype(t)+" "+name(n)+";")
            if not c["fields"] and not c["base"]: self.line("unsigned char dummy;")
            self.indent-=1; self.line("};")
        for f in funcs: self.line(self.signature(f)+";")
        for c in classes:
            n=c["name"]; data=cl(n); table=self.methods[n]
            entries=", ".join(f"[{self.slots[key]}] = (dm_method_pointer){fn(m['name'],m['owner'])}" for key,m in table.items()) or "0"
            self.line(f"static const dm_method_pointer dm_vtable_{n}[{max(1,len(self.slots))}] = {{{entries}}};")
            self.open("dm_object *dm_new_"+n+"("+(", ".join(self.ctype(t)+" "+name(v) for v,t in c["fields"]) or "void")+")")
            self.line(data+" *data = dm_alloc(1, sizeof(*data));")
            self.line("dm_object *obj = dm_alloc(1, sizeof(*obj));")
            self.line(f"obj->data = data; obj->vtable = dm_vtable_{n};")
            for v,_ in c["fields"]: self.line("data->"+self.field_path(n,v)+" = "+name(v)+";")
            self.line("return obj;"); self.close()
        for f in funcs:
            self.open(self.signature(f)); self.block(f["body"]); self.close()
        main=next((x for x in self.ir["functions"] if x["name"]=="main"),None)
        if main:
            self.line("#ifdef DEMIURGE_MAIN"); self.open("int main(void)")
            if main["return"]=="Void": self.line("dm_function_main();"); self.line("int64_t status=0;")
            else: self.line("int64_t status=dm_function_main();")
            self.line("demiurge_release_all();"); self.line("return (int)status;"); self.close(); self.line("#endif")
        forwards=[f"typedef struct {cl(c['name'])} {cl(c['name'])};" for c in classes]
        return "\n".join(["/* Generated by Demiurge. C11 structured profile. */",RUNTIME,*forwards,*self.typedefs,*self.out])+"\n"

def generate(ir): return Generator(ir).generate()
