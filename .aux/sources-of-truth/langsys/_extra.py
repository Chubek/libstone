"""General language-system kernels with useful structural operations."""
from __future__ import annotations
from typing import Any, Mapping
from ._kernelkit import make_kernel

def execute(operation: str, payload: Mapping[str, Any], options: Mapping[str, Any]) -> dict[str, Any]:
    data = payload.get("data", payload)
    if operation == "validate_input": return {"valid": isinstance(data, (Mapping, list, tuple)), "type": type(data).__name__}
    if operation == "normalize":
        if isinstance(data, Mapping): return {"data": {str(k): v for k, v in sorted(data.items(), key=lambda x: str(x[0]))}}
        return {"data": data}
    if operation == "summarize":
        if isinstance(data, Mapping): return {"keys": sorted(str(k) for k in data), "count": len(data)}
        return {"count": len(data) if hasattr(data, "__len__") else 1, "type": type(data).__name__}
    return {"data": data}

def build(name: str, category: str, stage: str, description: str):
    return make_kernel(name, category=category, stage=stage,
        operations=("validate_input", "normalize", "summarize"),
        input_types=("ir", "ast", "cfg"), output_types=("normalized", "diagnostics"),
        description=description, executor=execute)
