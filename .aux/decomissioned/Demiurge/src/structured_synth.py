"""Finite-example, typed SyGuS synthesis over Libstone's Headstone backend."""
from pathlib import Path
import re
import subprocess

SOLVER = Path(__file__).resolve().parents[1] / "build/sygus"
OPS = {
    "add": ("+", ("Int", "Int"), "Int"), "sub": ("-", ("Int", "Int"), "Int"),
    "mul": ("*", ("Int", "Int"), "Int"), "neg": ("-", ("Int",), "Int"),
    "lt": ("<", ("Int", "Int"), "Bool"), "le": ("<=", ("Int", "Int"), "Bool"),
    "eq": ("=", ("Int", "Int"), "Bool"), "and": ("and", ("Bool", "Bool"), "Bool"),
    "or": ("or", ("Bool", "Bool"), "Bool"), "not": ("not", ("Bool",), "Bool"),
    "if": ("ite", ("Bool", "Int", "Int"), "Int"),
    "if_bool": ("ite", ("Bool", "Bool", "Bool"), "Bool"),
}
DEFAULT = ["add", "sub", "mul", "neg", "lt", "eq", "if"]

def scalar(value, kind):
    return type(value) is bool if kind == "Bool" else (
        type(value) is int and -(1 << 63) <= value < (1 << 63))

def constant(value):
    return {"kind": "const", "type": "Bool" if type(value) is bool else "Int", "value": value}

def smt_literal(v):
    if type(v) is bool:
        return "true" if v else "false"
    return str(v) if v >= 0 else f"(- {-v})"

def problem(h):
    types, goal = [e["type"] for e in h["args"]], h["type"]
    ns = {"Int": "N", "Bool": "B"}
    grammar = {"Int": [], "Bool": ["true", "false"]}
    for i, t in enumerate(types):
        grammar[t].append(f"v{i}")
    grammar["Int"].extend(smt_literal(i) for i in h["constants"])
    for op in h["operators"]:
        symbol, inputs, result = OPS[op]
        grammar[result].append("(" + " ".join([symbol, *(ns[t] for t in inputs)]) + ")")
    order = [goal, "Bool" if goal == "Int" else "Int"]
    nonterminals = " ".join(f"({ns[t]} {t})" for t in order)
    productions = " ".join(f"({ns[t]} {t} ({' '.join(grammar[t])}))" for t in order)
    params = " ".join(f"(v{i} {t})" for i, t in enumerate(types))
    constraints = "\n".join("(constraint (= (target" +
        "".join(" " + smt_literal(v) for v in values) + ") " + smt_literal(result) + "))"
        for values, result in h["examples"])
    return f"(set-logic NIA)\n(synth-fun target ({params}) {goal}\n ({nonterminals}) ({productions}))\n{constraints}\n(check-synth)\n"

def parse_sexpr(text):
    tokens = re.findall(r"[^\s()]+|[()]", text)
    at = 0
    def parse():
        nonlocal at
        if at >= len(tokens): raise ValueError("truncated SyGuS reply")
        t = tokens[at]; at += 1
        if t != "(":
            if t == ")": raise ValueError("invalid SyGuS reply")
            return t
        out = []
        while at < len(tokens) and tokens[at] != ")": out.append(parse())
        if at == len(tokens): raise ValueError("unterminated SyGuS reply")
        at += 1
        return out
    result = parse()
    if at != len(tokens): raise ValueError("trailing SyGuS reply")
    return result

def decode_term(term, args):
    if isinstance(term, str):
        if term in ("true", "false"): return constant(term == "true")
        if re.fullmatch(r"[0-9]+", term): return constant(int(term))
        if re.fullmatch(r"v[0-9]+", term):
            i = int(term[1:])
            if i < len(args): return args[i]
        raise ValueError("unknown SyGuS term " + term)
    if not term: raise ValueError("empty SyGuS term")
    operands = [decode_term(t, args) for t in term[1:]]
    types = tuple(a["type"] for a in operands)
    # Negative literal may be emitted even if neg is not a grammar production.
    if term[0] == "-" and len(operands) == 1 and operands[0]["kind"] == "const":
        return constant(-operands[0]["value"])
    matches = [(op, result) for op, (symbol, ins, result) in OPS.items()
               if symbol == term[0] and ins == types]
    if len(matches) != 1: raise ValueError("unsupported SyGuS term " + str(term))
    op, result = matches[0]
    return {"kind": "op", "type": result, "op": op, "args": operands}

def replay(e, values):
    if e["kind"] == "input": return values[e["index"]]
    if e["kind"] == "const": result = e["value"]
    else:
        op = e["op"]; operands = e["args"]
        if op in ("if", "if_bool"):
            return replay(operands[1 if replay(operands[0], values) else 2], values)
        if op == "and":
            return replay(operands[0], values) and replay(operands[1], values)
        if op == "or":
            return replay(operands[0], values) or replay(operands[1], values)
        a = [replay(x, values) for x in operands]
        result = {"add": lambda: a[0]+a[1], "sub": lambda: a[0]-a[1],
                  "mul": lambda: a[0]*a[1], "neg": lambda: -a[0],
                  "lt": lambda: a[0]<a[1], "le": lambda: a[0]<=a[1],
                  "eq": lambda: a[0]==a[1], "ne": lambda: a[0]!=a[1],
                  "gt": lambda: a[0]>a[1], "ge": lambda: a[0]>=a[1], "not": lambda: not a[0]}[op]()
    if not scalar(result, e["type"]): raise ValueError("synthesis witness overflows Int")
    return result

def substitute(e, args):
    if e["kind"] == "input": return args[e["index"]]
    if e["kind"] == "op":
        return {**e, "args": [substitute(x, args) for x in e["args"]]}
    return e

def solve(h, budget):
    if budget < 1: raise ValueError("global synthesis budget exhausted")
    if not SOLVER.is_file(): raise ValueError("run make to build Demiurge's SyGuS driver")
    script = problem(h)
    r = subprocess.run([str(SOLVER), str(h["depth"]), str(budget)], input=script,
                       text=True, capture_output=True, timeout=30)
    if r.returncode:
        raise ValueError("SyGuS " + (r.stdout.strip().splitlines()[-1] if r.stdout.strip() else "error")
                         + ": " + r.stderr.strip())
    first, source = r.stdout.split("\n", 1)
    work, candidates = map(int, first.split())
    definition = parse_sexpr(source)
    if len(definition) != 1 or len(definition[0]) != 5 or definition[0][:2] != ["define-fun", "target"]:
        raise ValueError("invalid SyGuS definition")
    args = [{"kind": "input", "type": x["type"], "index": i} for i, x in enumerate(h["args"])]
    result = decode_term(definition[0][4], args)
    if result["type"] != h["type"] or not all(replay(result, v) == y for v, y in h["examples"]):
        raise ValueError("SyGuS witness failed signed-64 replay")
    trace={"work":work,"candidates":candidates,"evidence":"finite-examples",
           "solver":"Headstone/SMTLIB2 SyGuS","query":script,"definition":source.strip()}
    value=substitute(result,h["args"])
    if "ensures" in h:
        from structured_verify import verify
        trace["verification_query"]=verify(h,result)
        def training_term(x):
            if x["kind"]=="var": return args[int(x["name"][1:])]
            if x["kind"]=="op": return {**x,"args":[training_term(a) for a in x["args"]]}
            return x
        pre=training_term(h["requires"])
        if not all(replay(pre,v) for v,_ in h["examples"]):
            raise ValueError("synthesis example violates requires")
        trace["evidence"]="solver-checked-linear-contract"
        def bind(x):
            if x["kind"]=="var": return h["args"][int(x["name"][1:])]
            if x["kind"]=="op": return {**x,"args":[bind(a) for a in x["args"]]}
            return x
        value={"kind":"guard","type":value["type"],"test":bind(h["requires"]),"value":value}
    return value,trace

def reduce_solve(h,budget):
    """Synthesize a typed filter-map-fold implementation with LibSynth."""
    if budget < 1: raise ValueError("global synthesis budget exhausted")
    engine = SOLVER.with_name("engine")
    if not engine.is_file(): raise ValueError("run make to build LibSynth engine")
    import json
    # Learn is the existing MuLL/SequenceSynth host entry point.
    script="Learn("+json.dumps(h["examples"],separators=(",",":"))+", "+str(budget)+");\n"
    r=subprocess.run([str(engine)],input=script,text=True,capture_output=True,timeout=30)
    if r.returncode: raise ValueError("LibSynth reduction: "+r.stderr.strip())
    tag,count,f,m,rid=r.stdout.split()
    count,f,m,rid=map(int,(count,f,m,rid))
    if tag!="learn" or not(0<=f<5 and 0<=m<4 and 0<=rid<2 and 0<count<=budget):
        raise ValueError("invalid LibSynth witness")
    # Independent replay, rejecting overflow and checking exact expected values.
    def test(x): return (True,x>0,x<0,x%2==0,x%2!=0)[f]
    def transform(x): return (x,x*x,abs(x),-x)[m]
    for values, expected in h["examples"]:
        result=0
        for x in values:
            if test(x):
                y=1 if rid else transform(x)
                result+=y
                if not scalar(y,"Int") or not scalar(result,"Int"):
                    raise ValueError("reduction witness overflows Int")
        if result!=expected: raise ValueError("reduction witness failed replay")
    return {"kind":"reduction","type":"Int","args":h["args"],"filter":f,"map":m,"fold":rid}, {
        "work":count,"candidates":count,"evidence":"finite-examples","solver":"Firestone/LibSynth SequenceSynth",
        "filter":f,"map":m,"fold":rid}
