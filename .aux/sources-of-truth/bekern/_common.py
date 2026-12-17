"""Shared helpers, data structures, and utility functions for bekern domainlets."""

from __future__ import annotations

from collections import defaultdict
from collections.abc import Mapping, Sequence
from copy import deepcopy
from typing import Any


class BackendInputError(ValueError):
    """Raised for malformed but recoverable kernel input."""


def _items(payload: Mapping[str, Any], key: str, *, default: Sequence[Any] = ()) -> list[Any]:
    value = payload.get(key, default)
    if isinstance(value, (str, bytes)) or not isinstance(value, Sequence):
        raise BackendInputError(f"{key!r} must be a sequence")
    return list(value)


def _instructions(payload: Mapping[str, Any]) -> list[Any]:
    for key in ("instructions", "ops", "machine_ir", "ir"):
        if key in payload:
            return _items(payload, key)
    return []


def _insn_parts(instruction: Any) -> tuple[str, list[Any], dict[str, Any]]:
    if isinstance(instruction, str):
        return instruction.split()[0] if instruction.split() else "", instruction.split()[1:], {}
    if not isinstance(instruction, Mapping):
        raise BackendInputError("instructions must contain strings or objects")
    opcode = str(instruction.get("opcode", instruction.get("op", instruction.get("name", ""))))
    args = list(instruction.get("args", instruction.get("operands", ())))
    return opcode, args, dict(instruction)


def _operand_name(value: Any) -> str | None:
    if isinstance(value, str):
        return value if value.startswith(("%", "v", "tmp", "r", "x")) else None
    if isinstance(value, Mapping):
        for key in ("value", "name", "virtual", "reg"):
            candidate = value.get(key)
            if isinstance(candidate, str):
                return candidate
    return None


def _uses_defs(instruction: Any) -> tuple[set[str], set[str]]:
    opcode, args, obj = _insn_parts(instruction)
    defs: set[str] = set()
    uses: set[str] = set()
    explicit_def = obj.get("def", obj.get("defs", ()))
    explicit_use = obj.get("use", obj.get("uses", ()))
    if isinstance(explicit_def, str):
        explicit_def = [explicit_def]
    if isinstance(explicit_use, str):
        explicit_use = [explicit_use]
    if explicit_def is not None:
        defs.update(str(item) for item in explicit_def if item is not None)
    if explicit_use is not None:
        uses.update(str(item) for item in explicit_use if item is not None)
    if not defs and args:
        first = _operand_name(args[0])
        if first and (obj.get("result") is not None or opcode.startswith(("mov", "copy", "add", "sub", "mul", "load", "const"))):
            defs.add(first)
            args = args[1:]
    uses.update(
        name
        for name in (_operand_name(item) for item in args)
        if name is not None and name not in defs
    )
    return uses, defs


def _replace_operand(value: Any, replacements: Mapping[str, str]) -> Any:
    if isinstance(value, str):
        return replacements.get(value, value)
    if isinstance(value, Mapping):
        result = dict(value)
        for key in ("value", "name", "virtual", "reg"):
            if isinstance(result.get(key), str):
                result[key] = replacements.get(result[key], result[key])
        return result
    return value


def _copy_instructions(instructions: Sequence[Any]) -> list[Any]:
    return deepcopy(list(instructions))


def _live_intervals(instructions: Sequence[Any]) -> dict[str, dict[str, Any]]:
    intervals: dict[str, dict[str, Any]] = {}
    for position, instruction in enumerate(instructions):
        uses, defs = _uses_defs(instruction)
        for name in uses | defs:
            item = intervals.setdefault(name, {"name": name, "start": position, "end": position, "uses": []})
            item["start"] = min(item["start"], position)
            item["end"] = max(item["end"], position)
            if name in uses:
                item["uses"].append(position)
    return intervals


def _registers(kernel: Any, payload: Mapping[str, Any]) -> list[str]:
    supplied = payload.get("registers", payload.get("regclass"))
    if isinstance(supplied, Sequence) and not isinstance(supplied, (str, bytes)):
        return [str(item) for item in supplied]
    architecture = kernel.architecture
    classes = architecture.get("register_classes", {})
    if isinstance(supplied, str) and isinstance(classes, Mapping) and supplied in classes:
        return [str(item) for item in classes[supplied]]
    if isinstance(classes, Mapping):
        for key in ("GPR64", "GPR", "BPF_GPR", "GPR32"):
            if isinstance(classes.get(key), Sequence):
                return [str(item) for item in classes[key]]
    return [f"r{i}" for i in range(int(payload.get("register_count", 4)))]


def _interference_graph(intervals: Mapping[str, Mapping[str, Any]]) -> dict[str, set[str]]:
    names = sorted(intervals)
    graph: dict[str, set[str]] = defaultdict(set)
    for index, left in enumerate(names):
        left_interval = intervals[left]
        for right in names[index + 1:]:
            right_interval = intervals[right]
            if (
                int(left_interval.get("start", 0))
                <= int(right_interval.get("end", 0))
                and int(right_interval.get("start", 0))
                <= int(left_interval.get("end", 0))
            ):
                graph[left].add(right)
                graph[right].add(left)
    return graph


def _topological_order(instructions: Sequence[Any]) -> tuple[list[int], list[str]]:
    count = len(instructions)
    names: dict[str, int] = {}
    deps: list[set[int]] = [set() for _ in range(count)]
    for index, instruction in enumerate(instructions):
        uses, defs = _uses_defs(instruction)
        for name in uses:
            if name in names:
                deps[index].add(names[name])
        for name in defs:
            names[name] = index
    reverse: dict[int, set[int]] = defaultdict(set)
    indegree = [len(item) for item in deps]
    for node, parents in enumerate(deps):
        for parent in parents:
            reverse[parent].add(node)
    ready = [index for index, degree in enumerate(indegree) if degree == 0]
    order: list[int] = []
    while ready:
        node = ready.pop(0)
        order.append(node)
        for child in sorted(reverse[node]):
            indegree[child] -= 1
            if indegree[child] == 0:
                ready.append(child)
    if len(order) != count:
        return list(range(count)), ["dependency cycle detected; original order retained"]
    return order, []


def _leb128(value: int, *, signed: bool = False) -> list[int]:
    if value < 0 and not signed:
        raise BackendInputError("unsigned LEB128 cannot encode a negative value")
    result: list[int] = []
    more = True
    while more:
        byte = value & 0x7F
        value >>= 7
        if signed:
            sign = byte & 0x40
            more = not ((value == 0 and not sign) or (value == -1 and sign))
        else:
            more = value != 0
        result.append(byte | (0x80 if more else 0))
    return result


def _encode_values(payload: Mapping[str, Any], *, width: int = 4) -> dict[str, Any]:
    values = _items(payload, "values", default=payload.get("words", ()))
    encoded: list[int] = []
    for value in values:
        if isinstance(value, str):
            raw = value.removeprefix("0x")
            try:
                value = int(raw, 16) if raw != value else int(value)
            except ValueError as exc:
                raise BackendInputError(f"cannot encode value {value!r}") from exc
        if not isinstance(value, int):
            raise BackendInputError("values must be integers or integer strings")
        encoded.extend(int(value).to_bytes(width, "little", signed=False))
    return {"bytes": encoded, "hex": bytes(encoded).hex(), "width": width, "count": len(values)}


def _blocks(payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    raw_blocks = _items(payload, "blocks")
    result: list[dict[str, Any]] = []
    for index, block in enumerate(raw_blocks):
        if not isinstance(block, Mapping):
            raise BackendInputError("blocks must contain objects")
        item = deepcopy(dict(block))
        item.setdefault("name", f"block{index}")
        item.setdefault("successors", [])
        item.setdefault("frequency", 1.0)
        result.append(item)
    return result


def _interval_list(payload: Mapping[str, Any]) -> list[dict[str, Any]]:
    source = payload.get("live_ranges", payload.get("intervals"))
    if source is None:
        return list(_live_intervals(_instructions(payload)).values())
    if isinstance(source, Mapping):
        result = []
        for name, interval in source.items():
            if not isinstance(interval, Mapping):
                raise BackendInputError("live range values must be objects")
            item = dict(interval)
            item.setdefault("name", str(name))
            result.append(item)
        return result
    if isinstance(source, Sequence) and not isinstance(source, (str, bytes)):
        if not all(isinstance(item, Mapping) for item in source):
            raise BackendInputError("live ranges must contain objects")
        return [dict(item) for item in source]
    raise BackendInputError("live_ranges must be a mapping or sequence")


def _align(value: int, alignment: int) -> int:
    if alignment <= 0 or alignment & (alignment - 1):
        raise BackendInputError("alignment must be a positive power of two")
    return (value + alignment - 1) & -alignment


def _branch_targets(block: Mapping[str, Any]) -> list[str]:
    successors = block.get("successors", ())
    if isinstance(successors, str):
        return [successors]
    if isinstance(successors, Sequence):
        return [str(item) for item in successors]
    raise BackendInputError("block successors must be a sequence")


def _allocation(
    kernel: Any,
    payload: Mapping[str, Any],
    *,
    graph: bool = False,
) -> dict[str, Any]:
    """Generic register allocation: linear-scan (default) or graph-coloring variant."""
    interval_items = _interval_list(payload)
    if not interval_items:
        return {"assignment": {}, "spills": [], "active": []}
    sorted_intervals = sorted(interval_items, key=lambda item: (int(item.get("start", 0)), int(item.get("end", 0))))
    reglist = _registers(kernel, payload)
    if graph:
        interval_map = {str(item.get("name", index)): item for index, item in enumerate(sorted_intervals)}
        interference = _interference_graph(interval_map)
        ordered_nodes = sorted(interference, key=lambda name: -len(interference[name]))
        assignment: dict[str, str] = {}
        spills: list[str] = []
        for name in ordered_nodes:
            forbidden = {assignment[neighbor] for neighbor in interference.get(name, ()) if neighbor in assignment}
            available = [reg for reg in reglist if reg not in forbidden]
            if available:
                assignment[name] = available[0]
            else:
                assignment[name] = "spill"
                spills.append(name)
        replace_spills = sorted(reglist, reverse=True)
        for name in sorted_intervals:
            mapped = assignment.get(str(name.get("name", "")))
            if mapped == "spill" and replace_spills:
                replacer = next((reg for reg in replace_spills if reg not in assignment.values()), None)
                if replacer is not None:
                    assignment[str(name.get("name", ""))] = replacer
        assignment = {key: value for key, value in assignment.items() if value != "spill"}
        spills = [key for key, value in assignment.items() if value == "spill"]
        return {"assignment": assignment, "spills": spills, "active": reglist}
    active: list[dict[str, Any]] = []
    assignment = {}
    spills = []
    for interval in sorted_intervals:
        active = [item for item in active if int(item["end"]) >= int(interval.get("start", 0))]
        if len(active) < len(reglist):
            name = str(interval["name"])
            assignment[name] = reglist[len(active)]
            active.append(interval)
        else:
            spills.append(str(interval["name"]))
    return {"assignment": assignment, "spills": spills, "active": [str(interval["name"]) for interval in active]}
