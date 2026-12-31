"""Literal-aware, straight-line lowering of certified word expressions.

The native-literal profile is deliberately separate from the historical
register/live-in profile. Admission inspects the actual ArchSem syntax, not
mnemonics or samples. Only constant-count shifts are admitted when the target
masks its count. No memory, flags, tied operands or callable ABI is inferred.
"""
from __future__ import annotations

from dataclasses import dataclass
from archml.api import ArchMLError, Target


NATIVE_POLICY = "native"
_BINARY = {"+%": "add", "-%": "sub", "*%": "mul", "&": "and", "|": "or", "^": "xor", "<<": "shl", ">>": "lshr"}
_SHIFTS = {"shl", "lshr"}


def fail(message):
    raise ArchMLError(message)


def _type(expr, width):
    ty = expr.get("type", {})
    return ty.get("kind") in ("bits", "uint", "sint") and ty.get("width") == width


def _reg(expr, operands, width):
    if expr.get("op") != "read" or not _type(expr, width):
        return None
    operand = operands.get(expr.get("name"), {})
    if operand.get("kind") != "reg" or operand.get("direction") != "in":
        return None
    return expr["name"]


def _imm(expr, operands, width, shift):
    # Exactly one extension (or identity). In particular truncating an
    # immediate, then sign-extending it, is NOT an admitted recipe.
    conversion = expr.get("op")
    inner = expr.get("value", {}) if conversion in ("sext", "zext") else expr
    if inner.get("op") != "immediate":
        return None
    name = inner.get("name")
    operand = operands.get(name, {})
    if operand.get("kind") != "imm" or operand.get("direction") != "in":
        return None
    bits = operand["width"]
    signed = operand["signed"]
    if not _type(inner, bits) or inner["type"]["kind"] != ("sint" if signed else "uint"):
        return None
    if conversion in ("sext", "zext"):
        if not _type(expr, width) or bits >= width or (conversion == "sext") != signed:
            return None
    elif bits != width and not shift:
        return None
    # A shift count is a numeric operand, not a word-valued operand. Only
    # unsigned, unmasked immediate counts smaller than the source width pass.
    if shift and (signed or (1 << bits) > width):
        return None
    if not 1 <= bits <= width:
        return None
    return {"name": name, "signed": signed, "width": bits}


def _fits_reg(operand, index):
    low, high = operand.get("register_range", [0, (1 << operand["width"])-1])
    return low <= index <= high and 0 <= index < (1 << operand["width"])


def _upper_form(row, width, pool, target):
    """Recognize the exact ArchSem word32 upper-immediate materializer.

    This is not a generic expression operation: the only accepted result is a
    literal sign-extended 32-bit pattern with its low twelve bits cleared.
    """
    sem = row.get("semantics")
    if width not in (32,64) or not sem or sem.get("word_width") != width or row["width"] % 8:
        return None
    stmts=sem.get("statements",[]); effects=sem.get("effects",{})
    if len(stmts)!=2 or stmts[0].get("op")!="let" or stmts[1].get("op")!="write" or len(row["operands"])!=2:
        return None
    local,write=stmts
    if effects.get("reads",[]) or effects.get("writes",[]) != [write["name"]] or any(v for k,v in effects.items() if k not in ("reads","writes")):
        return None
    operands={o["name"]:o for o in row["operands"]}
    out=operands.get(write["name"],{})
    if out.get("kind")!="reg" or out.get("direction")!="out" or out.get("signed"):
        return None
    value=local["value"]; output=write["value"]
    if value.get("op")!="<<" or value.get("type")!={"kind":"uint","width":32}:
        return None
    if output.get("op")!="sext" or output.get("type")!={"kind":"sint","width":width} or output.get("value")!={"op":"local","type":{"kind":"uint","width":32},"name":local["name"]}:
        return None
    left,right=value["left"],value["right"]
    if right.get("op")!="constant" or right.get("value")!=12 or not _type(right,width):
        return None
    if left.get("op")!="zext" or left.get("type")!={"kind":"uint","width":32}:
        return None
    immediate=_imm(left,operands,32,False)
    if not immediate or immediate["signed"] or immediate["width"]!=20 or set(operands)!={write["name"],immediate["name"]}:
        return None
    feasible=sorted(r for r in pool if _fits_reg(out,r))
    if not feasible:
        return None
    try:
        probe={write["name"]:feasible[0],immediate["name"]:0}
        if target.decode(target.encode(row["name"],probe))!=(row["name"],probe):
            return None
    except ArchMLError:
        return None
    return {"id":row.get("id",row["name"]),"name":row["name"],"operation":"upper_literal",
            "inputs":[immediate["name"]],"output":write["name"],"registers":feasible,
            "bytes":row["width"]//8,"form":"upper_literal","immediate":immediate}


def upper_word(value,width):
    if type(value) is not int or not 0 <= value < 1<<20 or width not in (32,64):
        fail("invalid upper immediate literal")
    value <<= 12
    if value & (1<<31):
        value -= 1<<32
    return value & ((1<<width)-1)


def extra_forms(db, width, pool):
    """Admit exact immediate binary operations and masked register shifts.

    Register shifts have the *original* ArchSem truncation semantics; the
    concrete planner can only use them for a certified, in-range literal.
    """
    result = []
    target = Target(db)
    zero = db["registers"].get("zero")
    for row in db["instructions"]:
        upper=_upper_form(row,width,pool,target)
        if upper:
            result.append(upper)
            continue
        sem = row.get("semantics")
        if not sem or sem.get("word_width") != width or row["width"] % 8:
            continue
        statements = sem.get("statements", [])
        effects = sem.get("effects", {})
        if len(statements) != 1 or statements[0].get("op") != "write":
            continue
        if any(value for key, value in effects.items() if key not in ("reads", "writes")):
            continue
        stmt = statements[0]
        if len(row["operands"]) != 3:
            continue
        operands = {o["name"]: o for o in row["operands"]}
        output = operands.get(stmt["name"], {})
        if output.get("kind") != "reg" or output.get("direction") != "out" or output.get("signed"):
            continue
        expr = stmt["value"]
        op = _BINARY.get(expr.get("op"))
        if not op or not _type(expr, width):
            continue
        left, right = expr["left"], expr["right"]
        if op == "lshr" and (left.get("type", {}).get("kind") == "sint" or expr["type"]["kind"] == "sint"):
            continue
        left_name = _reg(left, operands, width)
        if not left_name:
            continue
        immediate = _imm(right, operands, width, op in _SHIFTS)
        if immediate:
            inputs = [left_name, immediate["name"]]
            reads = [left_name]
            form = "immediate"
        elif op in _SHIFTS and right.get("op") == "trunc":
            amount_width = right.get("type", {}).get("width", 0)
            if not 1 <= amount_width < width or 1 << amount_width != width:
                continue
            right_name = _reg(right.get("value", {}), operands, width)
            if not right_name:
                continue
            inputs = [left_name, right_name]
            reads = inputs
            form = "masked_shift"
        else:
            continue
        # All operands are exactly the visible semantic operands. Do not rely
        # on name conventions, or on implicit flag writes being unmodeled.
        if len(set(inputs + [stmt["name"]])) != 3 or set(inputs + [stmt["name"]]) != set(operands):
            continue
        if sorted(effects.get("reads", [])) != sorted(reads) or effects.get("writes", []) != [stmt["name"]]:
            continue
        reg_operands = [output, *(operands[x] for x in reads)]
        if any(o.get("signed") for o in reg_operands):
            continue
        feasible = sorted(r for r in pool if all(_fits_reg(o, r) for o in reg_operands))
        if not feasible:
            continue
        try:
            probe = {o["name"]: feasible[0] for o in reg_operands}
            if immediate:
                probe[immediate["name"]] = 0
            if target.decode(target.encode(row["name"], probe)) != (row["name"], probe):
                continue
        except ArchMLError:
            continue
        result.append({"id": row.get("id", row["name"]), "name": row["name"],
                       "operation": op, "inputs": inputs, "output": stmt["name"],
                       "registers": feasible, "bytes": row["width"]//8,
                       "form": form, "immediate": immediate,
                       "zero_source": zero is not None and _fits_reg(operands[left_name], zero)})
    return result


def immediate_word(value, spec, width):
    """Invert the exact sign/zero extension, never merely mask the literal."""
    if type(value) is not int or not 0 <= value < 1 << width:
        return None
    bits = spec["width"]
    if spec["signed"]:
        value = value - (1 << width) if value >= 1 << (width-1) else value
        return value if -(1 << (bits-1)) <= value < 1 << (bits-1) else None
    return value if value < 1 << bits else None


def _rank(row):
    return row["weight"], row["bytes"], row["id"]


@dataclass(frozen=True)
class NativeInventory:
    rows: tuple
    grammar: dict
    shift_counts: dict


def inventory(weighted, constants, width, operations=None):
    rows = tuple(sorted(weighted, key=_rank))
    generic = {row["operation"] for row in rows if row.get("form") is None}
    # A specialized-only shift is never a generic two-hole production.
    shifts = {row["operation"] for row in rows if row.get("form") in ("immediate", "masked_shift") and row["operation"] in _SHIFTS}
    counts = {}
    for op in shifts:
        suitable = [c for c in sorted(constants) if c < width and any(
            row["operation"] == op and (row["form"] == "masked_shift" or
                immediate_word(c, row["immediate"], width) is not None)
            for row in rows if row.get("form") in ("immediate", "masked_shift"))]
        if suitable:
            counts[op] = suitable
    available = generic | counts.keys()
    if operations is not None:
        if not isinstance(operations, list) or any(not isinstance(op, str) for op in operations) or len(operations) != len(set(operations)) or set(operations)-available:
            fail("invalid or unsupported native operation inventory (shifts require an in-range grammar constant)")
        available = set(operations)
    grammar = {}
    for op in sorted(available):
        # The HOL cost is per operation, not a native instruction-cost proof.
        # Generic binary rules use their register cost; fixed-count shifts use
        # the cheapest admitted form and retain their actual fixed count.
        forms = [r for r in rows if r["operation"] == op and (op in counts or r.get("form") is None)]
        grammar[op] = forms[0]
    return NativeInventory(rows, grammar, {op: counts[op] for op in counts if op in grammar})


def _evaluate(op, values, width):
    a, b = values
    mask = (1 << width)-1
    if op == "add": return (a+b)&mask
    if op == "shl" and 0 <= b < width: return (a << b)&mask
    fail("nonconstant or unsupported materialization step")


def plan(db, config, candidate):
    """Lower to a physical-instruction DAG with no literal live-ins."""
    from .backend import canonical
    width = db["registers"]["width"]
    zero = db["registers"].get("zero")
    leaves, nodes, memo = [], [], {}
    counter = 0
    zero_id = None

    def fresh():
        nonlocal counter
        label = "v"+str(counter)
        counter += 1
        return label

    def step(row, args, *, encoded=None, word=None, materialization=False):
        ident = fresh()
        entry = {"id": ident, "operation": row["operation"], "args": args,
                 "instruction": row["id"], "latency": row["latency"],
                 "materialization": materialization}
        if encoded is not None:
            entry["immediate"] = encoded
            entry["immediate_word"] = word
        nodes.append(entry)
        return ident

    def zero_leaf():
        nonlocal zero_id
        if zero is None:
            fail("native constant materialization requires a described hardwired zero register")
        if zero_id is None:
            zero_id = fresh()
            leaves.append({"id": zero_id, "value": 0, "fixed_register": zero})
        return zero_id

    def imm_rows(op, value, *, seed=False):
        found = []
        for row in config.rows:
            if row["operation"] != op or row.get("form") != "immediate" or seed and not row["zero_source"]:
                continue
            encoded = immediate_word(value, row["immediate"], width)
            if encoded is not None:
                found.append((row, encoded))
        return found

    def materialize(value):
        direct = imm_rows("add", value, seed=True)
        if direct:
            row, encoded = direct[0]
            return step(row, [zero_leaf()], encoded=encoded, word=value, materialization=True)
        # Prefer a checked upper-immediate seed and, if necessary, a signed
        # low twelve-bit correction. Validate the composed word (RV64's sign
        # extension matters at the signed 32-bit boundary).
        low=value&0xfff
        low=low-4096 if low>=2048 else low
        hi=((value-low)>>12)&0xfffff
        initial=upper_word(hi,width) if width in (32,64) else None
        if initial is not None and ((initial+low)&((1<<width)-1))==value:
            uppers=[r for r in config.rows if r.get("form")=="upper_literal"]
            corrections=imm_rows("add",low&((1<<width)-1)) if low else []
            if uppers and (not low or corrections):
                current=step(uppers[0],[],encoded=hi,word=initial,materialization=True)
                if low:
                    row,encoded=corrections[0]
                    current=step(row,[current],encoded=encoded,word=low&((1<<width)-1),materialization=True)
                return current
        # Constant chunks with a positive representable immediate. Choose a
        # single recipe whose seed can read the architectural zero register.
        choices = [r for r in config.rows if r["operation"] == "add" and r.get("form") == "immediate" and r["zero_source"]]
        doubles = [r for r in config.rows if r["operation"] == "add" and r.get("form") is None]
        if not choices:
            fail("no checked native constant materializer for target/literal")
        for add in choices:
            spec = add["immediate"]
            chunk = min(width-1, spec["width"]-int(spec["signed"]))
            if chunk < 1:
                continue
            shifts = imm_rows("shl", chunk)
            if not shifts and not doubles:
                continue
            digits, remaining = [], value
            while remaining:
                digits.append(remaining & ((1 << chunk)-1))
                remaining >>= chunk
            if not digits:
                digits = [0]
            digit = digits.pop()
            current = step(add, [zero_leaf()], encoded=digit, word=digit, materialization=True)
            for digit in reversed(digits):
                if shifts:
                    row, encoded = shifts[0]
                    current = step(row, [current], encoded=encoded, word=chunk, materialization=True)
                else:
                    for _ in range(chunk):
                        current = step(doubles[0], [current,current], materialization=True)
                if digit:
                    current = step(add, [current], encoded=digit, word=digit, materialization=True)
            return current
        fail("no checked native constant materializer for target/literal")

    def lower(expr):
        key = canonical(expr)
        if key in memo:
            return memo[key]
        if isinstance(expr, str):
            result = fresh()
            leaves.append({"id": result, "value": expr})
        elif type(expr) is int:
            result = materialize(expr)
        else:
            op, *args = expr
            if op not in config.grammar:
                fail("Henpeck candidate contains an unavailable native target operation")
            if op in _SHIFTS and (len(args) != 2 or type(args[1]) is not int or args[1] not in config.shift_counts.get(op, ())):
                fail("masked shifts must have an admitted literal count")
            immediate = imm_rows(op, args[1]) if len(args) == 2 and type(args[1]) is int else []
            if immediate:
                row, encoded = immediate[0]
                result = step(row, [lower(args[0])], encoded=encoded, word=args[1])
            else:
                forms = [r for r in config.rows if r["operation"] == op and (r.get("form") is None or op in _SHIFTS and r.get("form") == "masked_shift")]
                if not forms:
                    fail("no checked native form for certified expression")
                result = step(forms[0], [lower(x) for x in args])
        memo[key] = result
        return result

    result = lower(candidate)
    return leaves, nodes, result


def allocate(db, pool, config, leaves, scheduled, result, requested=None):
    """Replay exact physical reads and writes, including internal literals."""
    target = Target(db)
    width = db["registers"]["width"]
    by_id = {row["id"]: row for row in config.rows}
    selected = [by_id[n["instruction"]] for n in scheduled]
    if requested is not None:
        if not isinstance(requested, list) or any(type(x) is not int or x not in pool for x in requested) or len(requested) != len(set(requested)):
            fail("invalid or reserved native register pool")
        pool = sorted(requested)
    for row in selected:
        pool = sorted(set(pool) & set(row["registers"]))
    free = set(pool)
    place, symbolic, live_ins = {}, {}, []
    fixed = {leaf["id"] for leaf in leaves if "fixed_register" in leaf}
    uses = {leaf["id"]: 0 for leaf in leaves}
    for node in scheduled:
        uses[node["id"]] = 0
        for a in node["args"]:
            uses[a] += 1
    uses[result] += 1
    for leaf in leaves:
        if leaf["id"] in fixed:
            reg = leaf["fixed_register"]
        else:
            if not free:
                fail("register pressure exceeds admitted scratch registers")
            reg = min(free)
            free.remove(reg)
            live_ins.append({**leaf, "register": reg})
        place[leaf["id"]] = reg
        symbolic[reg] = leaf["value"]
    code = bytearray()
    emitted = []
    for node, row in zip(scheduled, selected):
        args = [place[a] for a in node["args"]]
        values = [symbolic[r] for r in args]
        for a in node["args"]:
            uses[a] -= 1
            if uses[a] == 0 and a not in fixed:
                free.add(place[a])
        if not free:
            fail("register pressure exceeds admitted scratch registers")
        reg = min(free)
        free.remove(reg)
        place[node["id"]] = reg
        if row.get("form") == "immediate":
            imm = immediate_word(node["immediate_word"], row["immediate"], width)
            if imm is None or imm != node["immediate"]:
                fail("immediate lowering/replay changed the mathematical word")
            operands = {row["inputs"][0]: args[0], row["immediate"]["name"]: imm, row["output"]: reg}
            values.append(node["immediate_word"])
        elif row.get("form")=="upper_literal":
            if args or not node["materialization"] or upper_word(node["immediate"],width)!=node["immediate_word"]:
                fail("upper-literal lowering/replay changed the mathematical word")
            operands={row["immediate"]["name"]:node["immediate"],row["output"]:reg}
        else:
            operands = {**dict(zip(row["inputs"], args)), row["output"]: reg}
        if row.get("form") == "masked_shift" and (type(values[1]) is not int or not 0 <= values[1] < width):
            fail("unsafe masked shift argument")
        encoded = target.encode(row["name"], operands)
        if target.decode(encoded) != (row["name"], operands):
            fail("selected native instruction encoding is ambiguous")
        if row.get("form")=="upper_literal":
            symbolic[reg]=upper_word(node["immediate"],width)
        elif node["materialization"]:
            if any(type(x) is not int for x in values):
                fail("materialization reads a dynamic value")
            symbolic[reg] = _evaluate(node["operation"], values, width)
        else:
            symbolic[reg] = [node["operation"], *values]
        emitted.append({**node, "register": reg, "operand_registers": operands,
                        "input_registers": args, "offset": len(code), "encoding": encoded.hex(),
                        "assembly": target.disassemble(encoded)})
        code.extend(encoded)
    return live_ins, emitted, place[result], bytes(code), symbolic[place[result]]
