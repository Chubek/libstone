"""Shared data helpers for ILKERN modules.

The common representation is deliberately untyped JSON: a module is a mapping
containing ``functions``, ``globals``, ``declarations``, and optional
``regions``/``dialects``.  A function contains ``blocks`` and optional
``entry``; a block contains ``instructions`` and optional ``terminator``.
Individual ILKERN kernels project that shape according to the profile selected
by the surrounding composition.
"""

from __future__ import annotations

from collections.abc import Iterable, Mapping, Sequence
from copy import deepcopy
from typing import Any, Callable


def data_of(payload: Mapping[str, Any]) -> Any:
    """Return the payload data, supporting both direct and bindlet-style input."""
    if not isinstance(payload, Mapping):
        return {}
    if "data" in payload:
        return payload["data"]
    return dict(payload)


def as_mapping(value: Any, *, default: Mapping[str, Any] | None = None) -> dict[str, Any]:
    if isinstance(value, Mapping):
        return {str(key): item for key, item in value.items()}
    if value is None:
        return dict(default or {})
    return {"data": value}


def as_list(value: Any) -> list[Any]:
    if value is None:
        return []
    if isinstance(value, list):
        return list(value)
    if isinstance(value, tuple):
        return list(value)
    if isinstance(value, (str, bytes, Mapping)):
        return [value]
    if isinstance(value, Iterable):
        return list(value)
    return [value]


def ensure_module(data: Any) -> dict[str, Any]:
    module = as_mapping(data)
    module.setdefault("functions", [])
    module.setdefault("globals", [])
    module.setdefault("declarations", [])
    return module


def ensure_function(value: Any) -> dict[str, Any]:
    function = as_mapping(value)
    function.setdefault("name", function.get("name", "anonymous"))
    function.setdefault("blocks", [])
    function.setdefault("locals", [])
    function.setdefault("entry", function.get("entry") or "entry")
    return function


def ensure_block(value: Any) -> dict[str, Any]:
    block = as_mapping(value)
    block.setdefault("name", block.get("name", "entry"))
    block.setdefault("instructions", [])
    block.setdefault("predecessors", [])
    block.setdefault("successors", [])
    return block


def ensure_instruction(value: Any) -> dict[str, Any]:
    instruction = as_mapping(value)
    instruction.setdefault("op", instruction.get("op", "nop"))
    instruction.setdefault("operands", [])
    instruction.setdefault("result", instruction.get("result", ""))
    return instruction


def module_functions(data: Any) -> list[dict[str, Any]]:
    return [ensure_function(item) for item in as_list(ensure_module(data).get("functions", []))]


def function_blocks(function: Mapping[str, Any]) -> list[dict[str, Any]]:
    return [ensure_block(item) for item in as_list(function.get("blocks", []))]


def block_instructions(block: Mapping[str, Any]) -> list[dict[str, Any]]:
    return [ensure_instruction(item) for item in as_list(block.get("instructions", []))]


def walk_functions(data: Any) -> Iterable[dict[str, Any]]:
    yield from module_functions(data)


def walk_blocks(data: Any) -> Iterable[dict[str, Any]]:
    for function in module_functions(data):
        yield from function_blocks(function)


def walk_instructions(data: Any) -> Iterable[dict[str, Any]]:
    for block in walk_blocks(data):
        yield from block_instructions(block)


def dispatched(
    operation_map: Mapping[str, Callable[[Any, Mapping[str, Any], Mapping[str, Any]], Any]],
    *,
    default: Callable[[str, Any, Mapping[str, Any], Mapping[str, Any]], Any] | None = None,
):
    """Build a kernel executor from a small operation dispatch table."""

    def executor(operation: str, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
        data = data_of(payload)
        handler = operation_map.get(operation)
        if handler is not None:
            return handler(data, payload, options)
        if default is not None:
            return default(operation, data, payload, options)
        return {"data": data, "operation": operation, "executed": True}

    return executor


def clone(value: Any) -> Any:
    return deepcopy(value)


def field(value: Any, name: str, default: Any = None) -> Any:
    if isinstance(value, Mapping):
        return value.get(name, default)
    return default
