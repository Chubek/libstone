#!/usr/bin/env python3
"""Schema boundary smoke tests. Requires fastjsonschema (draft-07)."""

import json
from pathlib import Path

import fastjsonschema

SCHEMAS = Path(__file__).resolve().parents[1] / "schemas"


def validator(name):
    schema = json.loads((SCHEMAS / name).read_text())
    return fastjsonschema.compile(schema)


def accepts(validate, document):
    try:
        validate(document)
        return True
    except fastjsonschema.JsonSchemaException:
        return False


proposal = validator("ssa-synthesis-proposal.schema.json")
cost = validator("ssa-synthesis-cost.schema.json")


def instruction(typ, op, args):
    return {"protocol": "dynamo.ssa-synthesis-proposal/v1",
            "instructions": [{"op": op, "result": "r", "type": typ, "args": args}]}


for typ, low, high in [
    ("i1", 0, 1),
    ("i8", -128, 127),
    ("i16", -32768, 32767),
    ("i32", -2147483648, 2147483647),
    ("i64", -9223372036854775808, 9223372036854775807),
]:
    for value in (low, high):
        assert accepts(proposal, instruction(typ, "const", [value]))
        assert accepts(proposal, instruction(typ, "add", ["input", value]))
    for value in (low - 1, high + 1):
        assert not accepts(proposal, instruction(typ, "const", [value]))
        assert not accepts(proposal, instruction(typ, "add", ["input", value]))
    assert accepts(proposal, instruction(typ, "copy", ["input"]))
    assert not accepts(proposal, instruction(typ, "const", ["input"]))
    assert not accepts(proposal, instruction(typ, "add", ["input"]))

weights = dict.fromkeys(("size", "latency", "throughput", "register_pressure"), 1)
table = {"protocol": "dynamo.ssa-synthesis-cost/v1", "target": "test",
         "objective": "size",
         "operations": {op: dict(weights) for op in ("const", "copy", "add", "sub", "mul")}}
assert accepts(cost, table)
table["operations"]["add"]["size"] = -1
assert not accepts(cost, table)
table["operations"]["add"]["size"] = 1000000001
assert not accepts(cost, table)
print("schema boundary tests passed")
