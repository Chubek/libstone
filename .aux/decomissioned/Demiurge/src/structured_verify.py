"""Fail-closed SMT verification for the supported linear scalar fragment.

The verifier checks a synthesized candidate over all signed-64 inputs satisfying
its precondition, not just its training examples. Unknown/unsupported is never
reported as proof. Expressions outside the fragment are rejected.
"""
from pathlib import Path
import subprocess
from structured_synth import smt_literal, parse_sexpr

SMT=Path(__file__).resolve().parents[1]/"build/smtcheck"
MIN=-(1<<63); MAX=(1<<63)-1

def conj(*parts):
    parts=list(dict.fromkeys(p for p in parts if p!="true"))
    if not parts: return "true"
    return parts[0] if len(parts)==1 else "(and "+" ".join(parts)+")"

def ite(cond,a,b):
    if a==b: return a
    if cond=="true": return a
    if cond=="false": return b
    return f"(ite {cond} {a} {b})"

def flatten_and(source):
    def flatten(x):
        if isinstance(x,list) and x and x[0]=="and":
            return [q for p in x[1:] for q in flatten(p)]
        return [x]
    def render(x):
        return "("+ " ".join(map(render,x))+")" if isinstance(x,list) else x
    return [render(x) for x in flatten(parse_sexpr(source)) if x!="true"]

def bound(t):
    return conj(f"(<= {smt_literal(MIN)} {t})",f"(<= {t} {MAX})")

def term(e,bindings):
    k=e["kind"]
    if k=="const":
        if e["type"] not in ("Int","Bool"): raise ValueError("SMT contract supports Int and Bool")
        return smt_literal(e["value"]),"true"
    if k=="input": return "v"+str(e["index"]),"true"
    if k=="var" and e["name"] in bindings: return bindings[e["name"]]
    if k!="op": raise ValueError("SMT contract supports scalar variables, constants, and linear operators")
    op=e["op"]
    a=[term(x,bindings) for x in e["args"]]
    vals=[v for v,_ in a]; defs=[d for _,d in a]
    if op in ("if","if_bool"):
        value=f"(ite {vals[0]} {vals[1]} {vals[2]})"
        return value,conj(defs[0],ite(vals[0],defs[1],defs[2]))
    if op in ("and","or"):
        value="("+op+" "+" ".join(vals)+")"
        guard=ite(vals[0],defs[1],"true") if op=="and" else ite(vals[0],"true",defs[1])
        return value,conj(defs[0],guard)
    if op=="mul" and not any(x["kind"]=="const" for x in e["args"]):
        raise ValueError("SMT contract verification is restricted to linear arithmetic")
    sym={"add":"+","sub":"-","neg":"-","mul":"*","lt":"<","le":"<=","gt":">","ge":">=",
         "eq":"=","ne":"distinct","not":"not"}.get(op)
    if sym is None: raise ValueError("operator not supported by linear SMT verification: "+op)
    value="("+sym+" "+" ".join(vals)+")"
    return value,conj(*defs,bound(value) if e["type"]=="Int" else "true")

def verify(h,candidate):
    if not SMT.is_file(): raise ValueError("run make to build Headstone SMT checker")
    bindings={f"v{i}":(f"v{i}","true") for i,_ in enumerate(h["args"])}
    value,defined=term(candidate,bindings)
    pre,predef=term(h["requires"],bindings)
    post,postdef=term(h["ensures"],{**bindings,"result":(value,defined)})
    lines=["(set-logic QF_LIA)"]
    for i,a in enumerate(h["args"]):
        v=f"v{i}"; lines.append(f"(declare-const {v} {a['type']})")
        if a["type"]=="Int": lines.append(f"(assert {bound(v)})")
    lines.extend("(assert "+p+")" for p in flatten_and(conj(predef,pre)))
    # Check each conjunct independently; the current linear solver is
    # deliberately incomplete for disjunctions. No UNKNOWN is accepted.
    obligations=list(dict.fromkeys(flatten_and(conj(defined,postdef,post))))
    if not obligations: obligations=["true"]
    lines.append("(check-sat)")
    for obligation in obligations:
        lines.extend(["(push 1)","(assert (not "+obligation+"))","(check-sat)","(pop 1)"])
    script="\n".join(lines)+"\n"
    r=subprocess.run([str(SMT)],input=script,text=True,capture_output=True,timeout=30)
    if r.returncode: raise ValueError("SMT checker error: "+r.stderr.strip())
    statuses=[s.strip() for s in r.stdout.splitlines() if s.strip() and s.strip()!="success"]
    if any(s not in ("sat","unsat","unknown") for s in statuses): raise ValueError("SMT checker rejected query: "+r.stdout.strip())
    if statuses!=["sat"]+["unsat"]*len(obligations):
        raise ValueError("SMT contract not verified (precondition and counterexample status: "+", ".join(statuses)+")")
    return script
