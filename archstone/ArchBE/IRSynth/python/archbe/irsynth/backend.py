"""Proof-carrying synthesized low-level backend, scheduling and register allocation."""
from __future__ import annotations

from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
from typing import Callable

from archml import api as ml
from archml.api import ArchMLError
from archml.api import Target
from ..irgen import isel
from ..irgen.targetfacts import _fingerprint
from . import native

SCHEMA = "archbe-selection/1"
PROFILE = "archbe-pgo/1"
OPS = {"add": 2, "sub": 2, "mul": 2, "and": 2, "or": 2, "xor": 2,
       "not": 1, "neg": 1, "shl": 2, "lshr": 2}
# Register-only pure arithmetic, no flags, memory, exceptions, sub-register
# effects, shifts with hardware-dependent masking, or implicit operands.
SELECTABLE = frozenset(("add", "sub", "mul", "and", "or", "xor", "not"))
NAME = re.compile(r"[A-Za-z_][A-Za-z0-9_]{0,63}\Z")
FILES = ("plan.hgp", "evidence.hge", "proof.fsp", "candidate.sexp",
         "rewritten.sexp", "rewrite.fsp", "rules.proofs")
MAX_FILE = 16 << 20


def fail(message):
    raise ArchMLError(message)


def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=True,
                      allow_nan=False).encode("ascii")


def uint(v, label, lo=0, hi=(1 << 64)-1):
    if type(v) is not int or not lo <= v <= hi:
        fail(f"{label} outside [{lo},{hi}]")
    return v


def validate_expr(expr, variables, width, *, patterns=False, depth=0, counter=None):
    if counter is None:
        counter = [0]
    counter[0] += 1
    if counter[0] > 256 or depth > 24:
        fail("expression complexity limit")
    if type(expr) is int:
        return uint(expr, "literal", hi=(1 << width)-1)
    if isinstance(expr, str):
        if expr in variables:
            return expr
        if patterns and expr.startswith("?") and NAME.fullmatch(expr[1:]):
            return expr
        fail(f"undeclared expression variable {expr!r}")
    if not isinstance(expr, list) or not expr or not isinstance(expr[0], str):
        fail("expression must be an operation list, variable or unsigned literal")
    op = expr[0]
    if op not in OPS or len(expr) != OPS[op]+1:
        fail(f"unsupported operation/arity {op!r}")
    return [op, *(validate_expr(x, variables, width, patterns=patterns,
                                depth=depth+1, counter=counter) for x in expr[1:])]


def sexp(expr):
    if isinstance(expr, list):
        return "(" + " ".join(sexp(x) for x in expr) + ")"
    return str(expr)


def parse_expr(source):
    # This reads the C++ engine's canonical surface output, never a proof.
    if len(source) > 65536:
        fail("candidate size limit")
    s = source.decode("ascii")
    tokens = re.findall(r"\(|\)|[A-Za-z_][A-Za-z0-9_]*|[0-9]+", s)
    pos = 0

    def take(depth=0):
        nonlocal pos
        if depth > 24 or pos >= len(tokens):
            fail("malformed candidate")
        t = tokens[pos]
        pos += 1
        if t == "(":
            result = []
            while pos < len(tokens) and tokens[pos] != ")":
                result.append(take(depth+1))
            if pos == len(tokens):
                fail("unterminated candidate")
            pos += 1
            return result
        if t == ")":
            fail("unexpected close")
        return int(t) if t.isdecimal() else t

    value = take()
    if pos != len(tokens) or sexp(value) + "\n" != s:
        fail("noncanonical candidate")
    return value


def fingerprint(db):
    return _fingerprint(db)


def target_model(db, *, literal_policy=None):
    if literal_policy not in (None, native.NATIVE_POLICY):
        fail("unknown literal policy")
    # Revalidate and detach from the caller before interpreting semantics.
    db = ml.inspect_database(db)
    regs = db["registers"]
    if not isinstance(regs,dict) or not {"width","count"} <= regs.keys():
        fail("target lacks a scalar physical register file; use ordinary ArchBE generation")
    w = uint(regs["width"], "word width", 1, 64)
    count = uint(regs["count"], "register count", 1, 4096)
    abi = db.get("abi_facts", {})
    forbidden = set(abi.get("unallocatable", []))
    if regs.get("zero") is not None:
        forbidden.add(regs["zero"])
    for key in ("stack_pointer", "return_address"):
        if abi.get(key) is not None:
            forbidden.add(abi[key])
    # Fragments explicitly declare their input/output register contract, not
    # a function ABI. Exclude conventional SP/LR aliases when described.
    for alias in ("sp", "rsp", "rbp", "lr", "ra", "fp", "gp", "tp"):
        if alias in regs.get("aliases", {}):
            forbidden.add(regs["aliases"][alias])
    pool = sorted(set(range(count)) - forbidden)
    instructions = []
    target = Target(db)
    for row in db["instructions"]:
        pattern = isel._semantic_pattern(row)
        # The native profile further excludes unused intermediate statements,
        # which may evaluate a trap even if the single write itself is pure.
        if literal_policy is not None and row.get("semantics") and (
            row["width"] % 8 or len(row["semantics"]["statements"]) != 1 or
            any(v for k,v in row["semantics"].get("effects",{}).items() if k not in ("reads","writes"))):
            continue
        if not pattern or pattern["source"] not in SELECTABLE or pattern["width"] != w:
            continue
        if any(l["constant"] or l["width"] != w for l in pattern["leaves"]):
            continue
        # No tied registers, relocation operands, hidden defs or in/out
        # aliases. All names are exactly the ArchSem read/write operands.
        ops = row["operands"]
        if any(o["kind"] != "reg" or o["direction"] not in ("in", "out") or o["signed"]
               for o in ops):
            continue
        outs = [o["name"] for o in ops if o["direction"] == "out"]
        ins = [l["name"] for l in pattern["leaves"]]
        if len(outs) != 1 or len(ins) != OPS[pattern["source"]] or len(ops) != len(ins)+1:
            continue
        feasible = set(pool)
        for operand in ops:
            low, high = operand.get("register_range", [0, (1 << operand["width"])-1])
            feasible &= set(r for r in pool if low <= r <= high and r < (1 << operand["width"]))
        if not feasible:
            continue
        try:
            probe={o["name"]:min(feasible) for o in ops}
            if target.decode(target.encode(row["name"],probe)) != (row["name"],probe):
                continue
        except ArchMLError:
            continue
        instructions.append({"id": row.get("id", row["name"]), "name": row["name"],
            "operation": pattern["source"], "inputs": ins, "output": outs[0],
            "registers": sorted(feasible), "bytes": row["width"]//8})
    if literal_policy is not None:
        instructions += native.extra_forms(db,w,pool)
    if not instructions:
        fail("no admitted pure register operations for BESynth; use ordinary ArchBE generation")
    return db, w, pool, sorted(instructions, key=lambda x: x["id"])


def profile_weights(db, instructions, profile=None, policy=None, overrides=None):
    stats = {}
    if profile is not None:
        if not isinstance(profile, dict) or set(profile) != {"schema", "target_sha256", "samples", "hot_count"}:
            fail("malformed PGO profile")
        if profile["schema"] != PROFILE or profile["target_sha256"] != fingerprint(db):
            fail("PGO profile target fingerprint mismatch")
        if not isinstance(profile["samples"], dict):
            fail("PGO samples must be an object")
        hot = uint(profile["hot_count"], "hot count", 1, 1000000)
        allowed = {i["id"] for i in instructions}
        if set(profile["samples"]) - allowed:
            fail("PGO sample names not in admitted instruction inventory")
        for key, row in profile["samples"].items():
            if not isinstance(row, dict) or set(row) != {"count", "cycles"}:
                fail("invalid PGO sample")
            c = uint(row["count"], "sample count", 1, 1 << 40)
            cycles = uint(row["cycles"], "sample cycles", 1, 1 << 50)
            stats[key] = (c, cycles)
    else:
        hot = 1
    if overrides is not None and (not isinstance(overrides,dict) or set(overrides)!={i["id"] for i in instructions}):
        fail("incomplete or unknown recorded cost overrides")
    weighted = []
    for row in instructions:
        c, cycles = stats.get(row["id"], (0, 0))
        latency = min(1000000, max(1, (cycles+c-1)//c)) if c else 1
        # Default is an explicit unit cost model, not an asserted hardware
        # latency. Profile weights trade code size against sampled cycles.
        weight = min(1000000, row["bytes"] + hot*latency) if profile is not None else 1
        if policy is not None:
            weight = uint(policy(dict(row), weight, c, cycles), "extension cost", 1, 1000000)
        if overrides is not None:
            weight = uint(overrides[row["id"]], "recorded cost", 1, 1000000)
        weighted.append({**row, "latency": latency, "weight": weight})
    if overrides is not None and set(overrides) != {i["id"] for i in weighted}:
        fail("incomplete or unknown recorded cost overrides")
    return weighted


def choose_inventory(weighted):
    chosen = {}
    for row in sorted(weighted, key=lambda r: (r["weight"], r["bytes"], r["id"])):
        chosen.setdefault(row["operation"], row)
    return chosen


def build_dag(expr, inventory):
    nodes, leaves, memo = [], [], {}

    def add(x):
        key = canonical(x)
        if key in memo:
            return memo[key]
        if not isinstance(x, list):
            id = "v" + str(len(memo))
            memo[key] = id
            leaves.append({"id": id, "value": x})
            return id
        op = x[0]
        if op not in inventory:
            fail("Henpeck candidate contains an unavailable target operation")
        args = [add(v) for v in x[1:]]
        id = "v" + str(len(memo))
        memo[key] = id
        row = inventory[op]
        nodes.append({"id": id, "operation": op, "args": args,
                      "instruction": row["id"], "latency": row["latency"]})
        return id

    result = add(expr)
    return leaves, nodes, result


def schedule(leaves, nodes, result):
    """Dependency-preserving critical path list scheduler, single issue."""
    by_id = {n["id"]: n for n in nodes}
    cp = {k: 0 for k in by_id}
    for node in reversed(nodes):
        for arg in node["args"]:
            if arg in cp:
                cp[arg] = max(cp[arg], cp[node["id"]] + node["latency"])
    available = {leaf["id"]: 0 for leaf in leaves}
    pending = dict(by_id)
    cycle = 0
    out = []
    while pending:
        ready = [n for n in pending.values() if all(a in available for a in n["args"])]
        if not ready:
            fail("cyclic instruction DAG")
        cycle = max(cycle, min(max((available[a] for a in n["args"]), default=0) for n in ready))
        eligible = [n for n in ready if all(available[a] <= cycle for a in n["args"])]
        n = min(eligible, key=lambda n: (-cp[n["id"]], n["id"]))
        out.append({**n, "cycle": cycle})
        available[n["id"]] = cycle + n["latency"]
        del pending[n["id"]]
        cycle += 1
    return out, available[result]


def allocate(db, inventory, leaves, scheduled, result, requested=None):
    """Last-use allocation over a scheduled pure SSA DAG; fail closed on pressure."""
    target = Target(db)
    selected = [inventory[n["operation"]] for n in scheduled]
    _, _, pool, _ = target_model(db)
    if requested is not None:
        if not isinstance(requested, list) or any(type(x) is not int for x in requested) or len(requested) != len(set(requested)):
            fail("register pool must be a unique list")
        if any(type(x) is not int or x not in pool for x in requested):
            fail("requested register is reserved or unavailable")
        pool = sorted(requested)
    # Intersect all chosen operand constraints. No spilling into unknown
    # memory/stack semantics. Every live-in occupies an explicit physical reg.
    for row in selected:
        pool = sorted(set(pool) & set(row["registers"]))
    free = set(pool)
    place = {}
    live_ins = []
    symbolic = {}
    uses = {leaf["id"]: 0 for leaf in leaves}
    for node in scheduled:
        uses[node["id"]] = 0
        for a in node["args"]:
            uses[a] += 1
    uses[result] += 1
    for leaf in leaves:
        if not free:
            fail("register pressure exceeds admitted scratch registers")
        reg = min(free)
        free.remove(reg)
        place[leaf["id"]] = reg
        symbolic[reg] = leaf["value"]
        live_ins.append({**leaf, "register": reg})
    code = bytearray()
    emitted = []
    for node, row in zip(scheduled, selected):
        args = [place[a] for a in node["args"]]
        arg_tree = [symbolic[r] for r in args]
        # All ArchSem reads occur before the one write; dying inputs are
        # legal candidates for reuse. Never reuse a still-live value.
        for value in node["args"]:
            uses[value] -= 1
            if uses[value] == 0:
                free.add(place[value])
        if not free:
            fail("register pressure exceeds admitted scratch registers")
        reg = min(free)
        free.remove(reg)
        place[node["id"]] = reg
        operands = {**dict(zip(row["inputs"], args)), row["output"]: reg}
        encoded = target.encode(row["name"], operands)
        if target.decode(encoded) != (row["name"], operands):
            fail("selected instruction encoding is ambiguous")
        symbolic[reg] = [node["operation"], *arg_tree]
        emitted.append({**node, "register": reg, "operand_registers": operands,
                        "input_registers":args, "offset": len(code), "encoding": encoded.hex(),
                        "assembly": target.disassemble(encoded)})
        code.extend(encoded)
    return live_ins, emitted, place[result], bytes(code), symbolic[place[result]]


def query_text(width, inputs, constants, inventory, goal, height, rules):
    if isinstance(inventory,native.NativeInventory):
        operators=[]
        for k,row in sorted(inventory.grammar.items()):
            if k in inventory.shift_counts:
                operators.extend([k,row["weight"],c] for c in inventory.shift_counts[k])
            else:
                operators.append([k,row["weight"]])
    else:
        operators=[[k, inventory[k]["weight"]] for k in sorted(inventory)]
    return sexp(["besynth", width, height, ["inputs", *inputs], ["constants", *constants],
                 ["operators", *operators], ["goal", goal], ["rules", *rules]]) + "\n"


def invoke(engine, command, query, proof_dir):
    engine = Path(engine).resolve(strict=True)
    try:
        proc = subprocess.run([str(engine), command, str(query), str(proof_dir)],
                              capture_output=True, timeout=60, check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        fail(f"BESynth execution failed: {exc}")
    if proc.returncode:
        fail("BESynth: " + proc.stderr.decode("utf-8", "replace")[:2000])


def _header():
    names = ", ".join("ARCHBE_" + k.upper() for k in OPS)
    return f"""/* Generated by ArchBE BESynth. Replay the accompanying proof before use. */
#ifndef ARCHBE_SELECTOR_H
#define ARCHBE_SELECTOR_H
#include <stddef.h>
#include <stdint.h>
enum archbe_op {{ ARCHBE_PARAM, ARCHBE_LITERAL, {names} }};
struct archbe_node {{ enum archbe_op op; uint64_t value; uint32_t child[2]; }};
/* Children are earlier SSA node indices. Repeated pattern variables must
   bind the same node. On success, bindings follow the query input order. */
int archbe_match(const struct archbe_node *,size_t,uint32_t,uint32_t *,size_t);
int archbe_eval(const uint64_t *,size_t,uint64_t *);
extern const unsigned char archbe_code[];
extern const size_t archbe_code_size;
struct archbe_live_in {{ uint32_t parameter, reg; uint64_t literal; }};
extern const struct archbe_live_in archbe_live_ins[];
extern const size_t archbe_live_in_count;
extern const uint32_t archbe_result_register;
#endif
"""


def selector_source(goal, inputs, width, live_ins, instructions, result_reg, code):
    mask = (1 << width)-1
    lines = ['#include "Selector.h"', '#include <limits.h>',
             'const unsigned char archbe_code[] = {' + (",".join(str(x) for x in code) or "0") + '};',
             f'const size_t archbe_code_size = {len(code)}u;',
             'int archbe_match(const struct archbe_node *n,size_t count,uint32_t root,uint32_t *binding,size_t cap){',
             f'  uint32_t saved[{max(1,len(inputs))}];',
             f'  if(!n||root>=count||count>UINT32_MAX'+ (f'||cap<{len(inputs)}u||!binding' if inputs else '') + ')return 0;']
    metadata=[]
    for leaf in live_ins:
        v=leaf["value"]
        param=str(inputs.index(v))+"u" if isinstance(v,str) else "UINT32_MAX"
        literal=0 if isinstance(v,str) else v
        metadata.append(f'{{{param},{leaf["register"]}u,UINT64_C({literal})}}')
    lines[4:4]=[
        'const struct archbe_live_in archbe_live_ins[] = {'+(",".join(metadata) or "{0,0,0}")+'};',
        f'const size_t archbe_live_in_count = {len(metadata)}u;',
        f'const uint32_t archbe_result_register = {result_reg}u;']
    for i in range(len(inputs)):
        lines.append(f'  saved[{i}]=UINT32_MAX;')
    if not inputs:
        lines.append('  (void)saved; (void)binding; (void)cap;')
    next_id = 0

    def match(expr, index):
        nonlocal next_id
        if type(expr) is int:
            lines.append(f'  if(n[{index}].op!=ARCHBE_LITERAL||n[{index}].value!=UINT64_C({expr}))return 0;')
        elif isinstance(expr, str):
            i = inputs.index(expr)
            lines.append(f'  if(saved[{i}]!=UINT32_MAX&&saved[{i}]!={index})return 0;')
            lines.append(f'  saved[{i}]={index};')
        else:
            lines.append(f'  if(n[{index}].op!=ARCHBE_{expr[0].upper()})return 0;')
            for k, arg in enumerate(expr[1:]):
                child = f'c{next_id}'
                next_id += 1
                lines.append(f'  uint32_t {child}=n[{index}].child[{k}];if({child}>={index})return 0;')
                match(arg, child)
    match(goal, "root")
    for i in range(len(inputs)):
        lines.append(f'  binding[{i}]=saved[{i}];')
    lines += ['  return 1;', '}', 'int archbe_eval(const uint64_t *in,size_t count,uint64_t *out){',
              f'  uint64_t r[{max([result_reg,*[i["register"] for i in instructions],*[i["register"] for i in live_ins],*[r for i in instructions for r in i["input_registers"]]])+1}]={{0}};',
              f'  if(!out||count!={len(inputs)}u||({len(inputs)}u&&!in))return 0;',
              f'  const uint64_t mask=UINT64_C({mask});']
    for leaf in live_ins:
        v = leaf["value"]
        val = f'in[{inputs.index(v)}]' if isinstance(v,str) else f'UINT64_C({v})'
        lines.append(f'  r[{leaf["register"]}]={val}&mask;')
    symbols = {"add":"+","sub":"-","mul":"*","and":"&","or":"|","xor":"^"}
    for n in instructions:
        args = [f'r[{v}]' for v in n["input_registers"]]
        if "immediate_word" in n:
            args.append(f'UINT64_C({n["immediate_word"]})')
        op=n["operation"]
        if op=="upper_literal":
            expr=f'UINT64_C({n["immediate_word"]})'
        elif op in ("shl","lshr"):
            symbol="<<" if op=="shl" else ">>"
            expr=f'({args[1]} >= {width}u ? UINT64_C(0) : {args[0]} {symbol} {args[1]})'
        else:
            expr = f'~{args[0]}' if op == "not" else f'{args[0]} {symbols[op]} {args[1]}'
        lines.append(f'  r[{n["register"]}]=({expr})&mask;')
    lines += [f'  *out=r[{result_reg}];return 1;', '}']
    return ("\n".join(lines)+"\n").encode("ascii")


@dataclass(frozen=True)
class BackendBundle:
    files: dict[str, bytes]

    def write(self, directory):
        target = Path(directory)
        if target.exists():
            fail("output directory already exists")
        target.parent.mkdir(parents=True, exist_ok=True)
        tmp = Path(tempfile.mkdtemp(prefix=".archbe-", dir=target.parent))
        try:
            for name, data in self.files.items():
                if Path(name).name != name or len(data) > MAX_FILE:
                    fail("unsafe or oversized artifact entry")
                (tmp/name).write_bytes(data)
            tmp.rename(target)
        finally:
            if tmp.exists():
                shutil.rmtree(tmp)


class IRSynth:
    """ArchBE synthesis SDK. Proof search is delegated to real Henpeck."""
    def __init__(self, engine):
        self.engine = Path(engine).resolve(strict=True)

    def _prepare(self, db, inputs, goal, constants, height, rules, profile, registers,
                 policy=None, overrides=None, extension_info=None, operations=None, literal_policy=None):
        db,w,pool,all_instructions = target_model(db,literal_policy=literal_policy)
        if (not isinstance(inputs,list) or len(inputs)>4 or
                any(not isinstance(n,str) or not NAME.fullmatch(n) or n.startswith("be_") for n in inputs)
                or len(set(inputs)) != len(inputs)):
            fail("invalid input names")
        goal = validate_expr(goal, inputs, w)
        def free(x):
            if isinstance(x,str):return {x}
            if isinstance(x,list):return set().union(*(free(v) for v in x[1:]))
            return set()
        if free(goal)!=set(inputs):fail("inputs must exactly name the source expression variables")
        if constants is None and literal_policy is not None:
            # Native compiler clients need not duplicate the literals already
            # present in their typed goal. Explicit inventories remain exact.
            def goal_literals(x):
                if type(x) is int:return {x}
                if isinstance(x,list):return set().union(*(goal_literals(v) for v in x[1:]))
                return set()
            constants=sorted(goal_literals(goal))
        if not isinstance(constants,list) or len(constants)>4 or any(type(x) is not int for x in constants) or len(set(constants))!=len(constants):
            fail("invalid constant inventory")
        constants = [uint(x,"constant",hi=(1<<w)-1) for x in constants]
        height = uint(height,"height",1,3)
        if not isinstance(rules,list) or len(rules)>32:
            fail("rewrite rule count limit")
        for r in rules:
            if not isinstance(r,list) or len(r)!=3 or r[0] not in ("proof","pattern"):
                fail("invalid rewrite rule")
            validate_expr(r[1],inputs,w,patterns=True)
            validate_expr(r[2],inputs,w,patterns=True)
        weighted = profile_weights(db,all_instructions,profile,policy,overrides)
        if literal_policy is not None:
            inventory = native.inventory(weighted,constants,w,operations)
        else:
            inventory = choose_inventory(weighted)
            if operations is not None:
                if not isinstance(operations,list) or any(not isinstance(op,str) for op in operations) or len(operations)!=len(set(operations)) or set(operations)-inventory.keys():fail("invalid or unsupported operation inventory")
                inventory={k:inventory[k] for k in sorted(operations)}
        request = {"schema":SCHEMA,"target_sha256":fingerprint(db),"width":w,
                   "inputs":inputs,"goal":goal,"constants":constants,"height":height,
                   "rules":rules,"profile":profile,"registers":registers,
                   "weights":{r["id"]:r["weight"] for r in weighted},"extension":extension_info,"operations":operations}
        if literal_policy is not None:
            request["literal_policy"]=literal_policy
        return db, inventory, request, query_text(w,inputs,constants,inventory,goal,height,rules)

    def _derive(self, db, inventory, request, proof_files, query):
        candidate = validate_expr(parse_expr(proof_files["candidate.sexp"]),request["inputs"],request["width"])
        if isinstance(inventory,native.NativeInventory):
            leaves,nodes,result=native.plan(db,inventory,candidate)
            scheduled,cycles=schedule(leaves,nodes,result)
            _,_,pool,_=target_model(db,literal_policy=native.NATIVE_POLICY)
            live_ins,instructions,reg,code,reconstructed=native.allocate(db,pool,inventory,leaves,scheduled,result,request["registers"])
        else:
            leaves, nodes, result = build_dag(candidate, inventory)
            scheduled, cycles = schedule(leaves,nodes,result)
            live_ins, instructions, reg, code, reconstructed = allocate(db,inventory,leaves,scheduled,result,request["registers"])
        if reconstructed != candidate:
            fail("scheduled allocation changed the certified expression")
        selection = {"schema":SCHEMA,"architecture":db["architecture"],"request":request,
                     "candidate":candidate,"live_ins":live_ins,"instructions":instructions,
                     "result_register":reg,"estimated_cycles":cycles,
                     "objective":"positive additive sampled-cost/size heuristic; no optimality claim",
                     "proof_scope":"pure total ArchSem word expression; virtual fragment live-ins, no function ABI"}
        if isinstance(inventory,native.NativeInventory):
            selection["clobbered_registers"]=sorted({n["register"] for n in instructions})
            selection["proof_scope"]="pure total ArchSem word expression; native literal lowering with exact immediate extension; no function ABI"
        files = {**proof_files,"Query.sexp":query.encode("ascii"),
                 "Selection.json":canonical(selection)+b"\n",
                 "Selector.h":_header().encode("ascii"),
                 "Selector.c":selector_source(request["goal"],request["inputs"],request["width"],
                                              live_ins,instructions,reg,code),
                 "Fragment.bin":code,
                 "Fragment.s":("\n".join(n["assembly"] for n in instructions)+"\n").encode("utf-8")}
        files["Manifest.json"] = canonical({"schema":SCHEMA,"files":
            {name:hashlib.sha256(data).hexdigest() for name,data in sorted(files.items())}})+b"\n"
        return BackendBundle(files)

    def synthesize(self, db, inputs, goal, *, constants=None, height=2, rules=None,
                   profile=None, registers=None, extension:Callable|None=None, operations=None, literal_policy=None):
        db, inventory, request, query = self._prepare(db,inputs,goal,constants if literal_policy is not None else constants or [],height,rules or [],
                                                      profile,registers,extension,extension_info=
            ({"language":getattr(extension,"language","native-policy"),"source_sha256":hashlib.sha256(getattr(extension,"source",b"") if isinstance(getattr(extension,"source",b""),bytes) else str(extension.source).encode()).hexdigest()} if extension else None),operations=operations,literal_policy=literal_policy)
        with tempfile.TemporaryDirectory(prefix="besynth-") as raw:
            root = Path(raw)
            (root/"Query.sexp").write_text(query,encoding="ascii")
            proof_dir = root/"proof"
            invoke(self.engine,"synthesize",root/"Query.sexp",proof_dir)
            invoke(self.engine,"verify",root/"Query.sexp",proof_dir)
            proofs = {name:(proof_dir/name).read_bytes() for name in FILES}
        return self._derive(db,inventory,request,proofs,query)

    def verify(self, db, bundle, *, expected_request=None):
        files = bundle.files
        names=set(FILES)|{"Query.sexp","Selection.json","Selector.h","Selector.c","Fragment.bin","Fragment.s","Manifest.json"}
        if set(files)!=names:fail("unexpected or missing bundle files")
        if any(not isinstance(data,bytes) or len(data)>MAX_FILE for data in files.values()):
            fail("invalid proof bundle file")
        try:
            info = json.loads(files["Selection.json"])
            r = info["request"]
            fields={"schema","target_sha256","width","inputs","goal","constants","height","rules","profile","registers","weights","extension","operations"}
            if set(r) not in (fields,fields|{"literal_policy"}) or "literal_policy" in r and r["literal_policy"]!=native.NATIVE_POLICY:fail("invalid request fields")
        except (ValueError,TypeError,KeyError) as exc:fail(f"invalid manifest: {exc}")
        if r["extension"] is not None:
            ex=r["extension"]
            if not isinstance(ex,dict) or set(ex)!={"language","source_sha256"} or not isinstance(ex["language"],str) or not re.fullmatch(r"[a-f0-9]{64}",ex["source_sha256"]):fail("invalid recorded extension metadata")
        if expected_request is not None and r != expected_request:
            fail("requested specification/profile mismatch")
        db, inventory, normalized, query = self._prepare(db,r["inputs"],r["goal"],r["constants"],
            r["height"],r["rules"],r["profile"],r["registers"],
            overrides=r["weights"] if r["extension"] is not None else None,extension_info=r["extension"],operations=r["operations"],literal_policy=r.get("literal_policy"))
        if normalized != r:
            fail("noncanonical or different request")
        with tempfile.TemporaryDirectory(prefix="besynth-replay-") as raw:
            root = Path(raw)
            (root/"Query.sexp").write_text(query,encoding="ascii")
            for name in FILES:
                (root/name).write_bytes(files[name])
            invoke(self.engine,"verify",root/"Query.sexp",root)
        reconstructed = self._derive(db,inventory,normalized,{n:files[n] for n in FILES},query)
        if files != reconstructed.files:
            fail("generated backend code, schedule, allocation or manifest differs from proof replay")
        return True

    @staticmethod
    def from_generated(outputs):
        """Recover the binary proof bundle from the legacy text-only pipeline."""
        prefixes = {path.split("/", 1)[0] for path in outputs
                    if path.startswith(("IRSynth/", "BESynth/"))}
        if len(prefixes) != 1:
            fail("expected exactly one IRSynth or BESynth artifact prefix")
        prefix = prefixes.pop() + "/"
        files={}
        for path,content in outputs.items():
            if not path.startswith(prefix):continue
            name=path.removeprefix(prefix)
            if name=="Fragment.bin.hex":
                files["Fragment.bin"]=bytes.fromhex(content)
            else:
                files[name]=content.encode("utf-8")
        return BackendBundle(files)

    @staticmethod
    def load(directory):
        root=Path(directory)
        names=set(FILES)|{"Query.sexp","Selection.json","Selector.h","Selector.c","Fragment.bin","Fragment.s","Manifest.json"}
        if {p.name for p in root.iterdir()}!=names:
            fail("unexpected or missing bundle files")
        files={}
        for name in names:
            p=root/name
            if not p.is_file() or p.is_symlink() or p.stat().st_size>MAX_FILE:
                fail("invalid bundle path")
            files[name]=p.read_bytes()
        return BackendBundle(files)


class ProfileCollector:
    """Merge measurement samples, without pretending to measure target hardware."""
    def __init__(self, db, hot_count=1, *, literal_policy=None):
        checked,_,_,inventory=target_model(db,literal_policy=literal_policy)
        self.target_sha256=fingerprint(checked)
        self.allowed={r["id"] for r in inventory}
        self.hot_count=uint(hot_count,"hot count",1,1000000)
        self.samples={}

    def observe(self,instruction,count,cycles):
        if instruction not in self.allowed:fail("sample instruction not admitted")
        count=uint(count,"count",1,1<<40);cycles=uint(cycles,"cycles",1,1<<50)
        row=self.samples.get(instruction,{"count":0,"cycles":0})
        self.samples[instruction]={"count":uint(row["count"]+count,"count",1,1<<40),
                                   "cycles":uint(row["cycles"]+cycles,"cycles",1,1<<50)}
        return self

    def snapshot(self):
        return {"schema":PROFILE,"target_sha256":self.target_sha256,"hot_count":self.hot_count,
                "samples":json.loads(json.dumps(self.samples))}

BESynth = IRSynth
