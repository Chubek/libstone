from __future__ import annotations
from typing import Any
from .serialize_json import to_data

def dumps(value: Any, **_: Any) -> str:
    """Emit a simple Confuse-compatible ``key = value`` configuration."""
    data = to_data(value)
    if not isinstance(data, dict):
        return f"value = {data!r}\n"
    lines = []
    for k, v in data.items():
        lines.append(f"{k} = {v!r}" if not isinstance(v, (dict, list)) else f"{k} = {v!r}")
    return "\n".join(lines) + "\n"

__all__ = ["dumps"]
