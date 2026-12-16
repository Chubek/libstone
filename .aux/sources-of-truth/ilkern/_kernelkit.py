"""Runtime and discovery helpers shared by ILKERN domainlets."""

from __future__ import annotations

import json
from collections.abc import Callable, Mapping, Sequence
from copy import deepcopy
from dataclasses import dataclass, field
from typing import Any


class IlkernInputError(ValueError):
    """Raised when an ILKERN kernel receives malformed input."""


IlkernExecutor = Callable[
    [str, Mapping[str, Any], Mapping[str, Any]],
    Any,
]


def _copy_jsonish(value: Any) -> Any:
    if isinstance(value, Mapping):
        return {str(key): _copy_jsonish(item) for key, item in value.items()}
    if isinstance(value, tuple):
        return [_copy_jsonish(item) for item in value]
    if isinstance(value, list):
        return [_copy_jsonish(item) for item in value]
    if isinstance(value, set | frozenset):
        return sorted((_copy_jsonish(item) for item in value), key=repr)
    return value


def _stable_unique(values: Sequence[str]) -> tuple[str, ...]:
    seen: set[str] = set()
    unique: list[str] = []
    for raw in values:
        item = str(raw).strip()
        if item and item not in seen:
            seen.add(item)
            unique.append(item)
    return tuple(unique)


def _default_execute(
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any],
) -> Any:
    """Fallback behavior for declarative ILKERN kernels."""
    data = payload.get("data", payload)
    if "validate" in operation:
        return {"valid": isinstance(data, (Mapping, list, tuple)), "type": type(data).__name__}
    if "describe" in operation or "summary" in operation:
        if isinstance(data, Mapping):
            return {"keys": sorted(str(key) for key in data), "count": len(data)}
        if isinstance(data, (list, tuple, set, frozenset)):
            return {"count": len(data), "type": type(data).__name__}
        return {"type": type(data).__name__}
    if "normalize" in operation:
        if isinstance(data, Mapping):
            return {"data": {str(key): value for key, value in sorted(data.items(), key=lambda item: str(item[0]))}, "normalized": True}
        return {"data": data, "normalized": True}
    if "build_cfg" in operation or "split_blocks" in operation:
        items = data if isinstance(data, list) else payload.get("instructions", [])
        return {
            "nodes": [{"id": index, "data": item} for index, item in enumerate(items)],
            "edges": [[index, index + 1] for index in range(max(0, len(items) - 1))],
        }
    return {"data": data, "operation": operation, "executed": True}


@dataclass(frozen=True)
class IlkernKernel:
    """Executable ILKERN domainlet descriptor."""

    name: str
    category: str
    stage: str
    operations: tuple[str, ...]
    input_types: tuple[str, ...]
    output_types: tuple[str, ...]
    description: str
    metadata: dict[str, Any] = field(default_factory=dict)
    executor: IlkernExecutor | None = field(default=None, repr=False, compare=False)

    def __post_init__(self) -> None:
        name = self.name.strip()
        category = self.category.strip()
        stage = self.stage.strip()
        description = self.description.strip() or f"{name} ilkern kernel"
        operations = _stable_unique(self.operations)
        input_types = _stable_unique(self.input_types)
        output_types = _stable_unique(self.output_types)
        if not name:
            raise ValueError("ILKERN kernel name must be non-empty")
        if not category or not stage:
            raise ValueError(f"{name}: category and stage must be non-empty")
        if not operations:
            raise ValueError(f"{name}: at least one operation must be advertised")
        object.__setattr__(self, "name", name)
        object.__setattr__(self, "category", category)
        object.__setattr__(self, "stage", stage)
        object.__setattr__(self, "description", description)
        object.__setattr__(self, "operations", operations)
        object.__setattr__(self, "input_types", input_types)
        object.__setattr__(self, "output_types", output_types)
        object.__setattr__(self, "metadata", deepcopy(self.metadata))

    def run(
        self,
        payload: Mapping[str, Any] | None = None,
        **options: Any,
    ) -> dict[str, Any]:
        if payload is not None and not isinstance(payload, Mapping):
            raise TypeError(f"{self.name}: payload must be a mapping, got {type(payload).__name__}")
        normalized_payload = {str(key): value for key, value in (payload or {}).items()}
        requested = options.get("operation", self.operations[0])
        operation = self.operations[0] if requested is None else str(requested)
        diagnostics: list[dict[str, Any]] = []
        status = "ok"
        value: Any = _copy_jsonish(normalized_payload)
        if operation not in self.operations:
            status = "error"
            value = {}
            diagnostics.append({
                "severity": "error",
                "code": "unsupported-operation",
                "message": f"{self.name} does not advertise operation {operation!r}",
                "available_operations": list(self.operations),
            })
        elif self.executor is not None:
            try:
                value = self.executor(operation, normalized_payload, dict(options))
            except (IlkernInputError, KeyError, TypeError, ValueError) as exc:
                status = "error"
                value = {}
                diagnostics.append({
                    "severity": "error",
                    "code": "invalid-input",
                    "message": str(exc),
                })
        else:
            value = _default_execute(operation, normalized_payload, dict(options))
        return {
            "kernel": self.name,
            "category": self.category,
            "stage": self.stage,
            "operations": list(self.operations),
            "input_types": list(self.input_types),
            "output_types": list(self.output_types),
            "description": self.description,
            "metadata": _copy_jsonish(self.metadata),
            "payload": _copy_jsonish(normalized_payload),
            "options": dict(options),
            "result": {
                "status": status,
                "operation": operation,
                "value": _copy_jsonish(value),
                "diagnostics": diagnostics,
            },
        }

    @property
    def contract(self) -> dict[str, Any]:
        return deepcopy(self.metadata.get("contract", {}))

    @property
    def algorithm(self) -> str:
        return str(self.contract.get("algorithm", self.name.rsplit(".", 1)[-1]))

    @property
    def complexity(self) -> str:
        return str(self.contract.get("complexity", "O(n)"))

    @property
    def advertisement(self) -> dict[str, Any]:
        metadata = {
            "layer": "ilkern",
            "category": self.category,
            "stage": self.stage,
            "operations": list(self.operations),
            "algorithm": self.algorithm,
            "complexity": self.complexity,
            **_copy_jsonish(self.metadata),
        }
        return {
            "name": self.name,
            "version": "1.0.0",
            "capabilities": {
                "operations": list(self.operations),
                "input_types": list(self.input_types),
                "output_types": list(self.output_types),
                "operation_contracts": _copy_jsonish(self.contract.get("operation_contracts", {})),
            },
            "resources": {"memory_mb": 64, "compute_intensity": "medium"},
            "endpoints": {},
            "metadata": metadata,
        }

    def main(self, argv: Sequence[str] | None = None) -> int:
        payload, options = parse_kernel_argv(argv)
        print(json.dumps(self.run(payload, **options), sort_keys=True, default=str))
        return 0


def _coerce_scalar(text: str) -> Any:
    lowered = text.lower()
    if lowered == "true":
        return True
    if lowered == "false":
        return False
    if lowered == "null":
        return None
    try:
        return int(text, 16) if text.startswith(("0x", "-0x", "+0x")) else int(text)
    except ValueError:
        try:
            return float(text)
        except ValueError:
            return text


def parse_kernel_argv(argv: Sequence[str] | None) -> tuple[dict[str, Any], dict[str, Any]]:
    """Parse ``key=value`` arguments into a payload and kernel options."""
    payload: dict[str, Any] = {}
    options: dict[str, Any] = {}
    for token in argv or ():
        if not token:
            continue
        if token.startswith("@"):
            with open(token[1:], encoding="utf-8") as handle:
                loaded = json.load(handle)
            if not isinstance(loaded, Mapping):
                raise ValueError(f"{token}: JSON payload file must contain an object")
            payload.update({str(key): value for key, value in loaded.items()})
            continue
        if token[:1] in "[{":
            loaded = json.loads(token)
            if isinstance(loaded, Mapping):
                payload.update({str(key): value for key, value in loaded.items()})
            else:
                options.setdefault("args", []).append(loaded)
            continue
        key, separator, raw_value = token.partition("=")
        key = key.strip()
        if not key:
            raise ValueError(f"invalid kernel option {token!r}: missing key")
        value: Any
        if not separator:
            value = True
        else:
            raw_value = raw_value.strip()
            if raw_value[:1] in "[{":
                try:
                    value = json.loads(raw_value)
                except json.JSONDecodeError:
                    value = raw_value
            else:
                value = _coerce_scalar(raw_value)
        if key == "operation":
            options[key] = value
        else:
            payload[key] = value
    return payload, options


def contract_for(name: str, operations: Sequence[str]) -> dict[str, Any]:
    stem = name.rsplit(".", 1)[-1]
    return {
        "algorithm": stem.replace("_", " "),
        "complexity": "O(n)",
        "deterministic": True,
        "operation_contracts": {
            operation: {"name": operation, "pure": True, "failure": "diagnostics"}
            for operation in operations
        },
        "invariants": [
            "the ILKERN JSON module shape remains language-neutral",
            "every transformation preserves source locations when present",
            "composable kernels can be reordered without changing declared contracts",
        ],
    }


def make_kernel(
    name: str,
    *,
    category: str,
    stage: str,
    operations: Sequence[str],
    input_types: Sequence[str],
    output_types: Sequence[str],
    description: str,
    metadata: Mapping[str, Any] | None = None,
    executor: IlkernExecutor | None = None,
) -> IlkernKernel:
    merged_metadata = dict(metadata or {})
    merged_metadata.setdefault("contract", contract_for(name, operations))
    return IlkernKernel(
        name=name,
        category=category,
        stage=stage,
        operations=tuple(operations),
        input_types=tuple(input_types),
        output_types=tuple(output_types),
        description=description,
        metadata=merged_metadata,
        executor=executor,
    )
