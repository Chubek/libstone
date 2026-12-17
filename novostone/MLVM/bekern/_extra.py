"""Deterministic backend utility kernels for validation and canonicalization."""
from __future__ import annotations
from typing import Any, Mapping
from ._kernelkit import make_bekern_kernel

def execute(operation: str, payload: Mapping[str, Any], options: Mapping[str, Any]) -> dict[str, Any]:
    ins = payload.get("instructions", payload.get("machine_ir", []))
    if not isinstance(ins, list): raise TypeError("instructions must be a list")
    if operation == "validate_input": return {"valid": True, "count": len(ins)}
    if operation == "normalize":
        out = []
        for item in ins:
            if isinstance(item, Mapping):
                d = dict(item); d.setdefault("opcode", d.get("op", "nop")); out.append(d)
            else: out.append({"opcode": str(item)})
        return {"instructions": out, "changed": out != ins}
    if operation == "summarize":
        opcodes = [str(i.get("opcode", i.get("op", ""))) for i in ins if isinstance(i, Mapping)]
        return {"count": len(ins), "opcodes": sorted(set(opcodes)), "unique": len(set(opcodes))}
    return {"instructions": ins}

def build(name: str, category: str, stage: str, description: str):
    return make_bekern_kernel(name, category=category, stage=stage,
        operations=("validate_input", "normalize", "summarize"),
        input_types=("machine_ir", "instructions"), output_types=("machine_ir", "diagnostics"),
        description=description, executor=execute)
