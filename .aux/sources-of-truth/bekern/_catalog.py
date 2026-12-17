"""Shared implementation contracts for backend compiler kernels."""

from __future__ import annotations

from typing import Any


def contract_for(name: str, operations: tuple[str, ...]) -> dict[str, Any]:
    stem = name.rsplit(".", 1)[-1]
    family = stem.split("_", 1)[0]
    complexity = "O(n)"
    if any("graph" in op or "schedule" in op for op in operations):
        complexity = "O(V+E)"
    elif any("alloc" in op or "color" in op for op in operations):
        complexity = "O(V²)"
    elif any("encode" in op or "emit" in op for op in operations):
        complexity = "O(n)"
    return {
        "algorithm": stem.replace("_", " "),
        "family": family,
        "complexity": complexity,
        "deterministic": True,
        "operation_contracts": {
            op: {"name": op, "pure": True, "failure": "diagnostics"}
            for op in operations
        },
        "invariants": [
            "machine IR remains well-formed",
            "register and calling-convention constraints are preserved",
        ],
    }
