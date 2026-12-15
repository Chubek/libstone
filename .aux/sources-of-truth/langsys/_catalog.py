"""Shared implementation contracts for language-system kernels."""

from __future__ import annotations

from typing import Any


_COMPLEXITY = {
    "parse": "O(n)", "lex": "O(n)", "fold": "O(n)", "propagate": "O(n)",
    "resolve": "O(n)", "infer": "O(n·α(n))", "build": "O(V+E)",
    "dominator": "O(V·E)", "loop": "O(V+E)", "eliminate": "O(V+E)",
    "inline": "O(n)", "unroll": "O(n·k)", "rewrite": "O(n·r)",
    "analy": "O(V+E)", "validate": "O(n)", "emit": "O(n)",
}


def contract_for(name: str, operations: tuple[str, ...]) -> dict[str, Any]:
    """Build a concrete, serializable contract from a kernel's operation list."""
    stem = name.rsplit(".", 1)[-1]
    complexity = "O(n)"
    for token, value in _COMPLEXITY.items():
        if token in stem or any(token in op for op in operations):
            complexity = value
            break
    return {
        "algorithm": stem.replace("_", " "),
        "complexity": complexity,
        "deterministic": True,
        "operation_contracts": {
            op: {"name": op, "pure": True, "failure": "diagnostics"}
            for op in operations
        },
        "invariants": [
            "input and output types match the advertised contract",
            "diagnostics are structured and do not mutate the input",
        ],
    }
