"""Shared helpers for langsys compiler and interpreter kernels."""

from __future__ import annotations

from dataclasses import dataclass, field
import json
from collections.abc import Mapping, Sequence
from typing import Any, Callable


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


def _stable_unique(items: Sequence[str]) -> tuple[str, ...]:
    seen: set[str] = set()
    unique: list[str] = []
    for raw_item in items:
        item = str(raw_item).strip()
        if not item or item in seen:
            continue
        seen.add(item)
        unique.append(item)
    return tuple(unique)

def _default_execute(operation: str, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    """Useful fallback for declarative kernels that do not need a custom engine."""
    data = payload.get("data", payload)
    if "validate" in operation:
        return {"valid": isinstance(data, (Mapping, list, tuple)), "type": type(data).__name__}
    if "summar" in operation or operation.startswith("describe"):
        if isinstance(data, Mapping): return {"keys": sorted(str(k) for k in data), "count": len(data)}
        return {"count": len(data) if hasattr(data, "__len__") else 1, "type": type(data).__name__}
    if "normalize" in operation:
        return {"data": ({str(k): v for k, v in sorted(data.items(), key=lambda item: str(item[0]))} if isinstance(data, Mapping) else data), "normalized": True}
    if operation in {"build_cfg", "split_blocks"}:
        items = data if isinstance(data, list) else payload.get("instructions", [])
        return {"nodes": [{"id": i, "data": item} for i, item in enumerate(items)], "edges": [[i, i + 1] for i in range(max(0, len(items) - 1))]}
    if "fold" in operation or "propagat" in operation:
        return {"data": data, "changed": False, "diagnostics": []}
    return {"data": data, "operation": operation, "executed": True}


@dataclass(frozen=True)
class LangsysKernel:
    name: str
    category: str
    stage: str
    operations: tuple[str, ...]
    input_types: tuple[str, ...]
    output_types: tuple[str, ...]
    description: str
    metadata: dict[str, Any] = field(default_factory=dict)
    executor: Callable[[str, Mapping[str, Any], Mapping[str, Any]], Any] | None = field(default=None, repr=False, compare=False)

    def __post_init__(self) -> None:
        name = self.name.strip()
        category = self.category.strip()
        stage = self.stage.strip()
        operations = _stable_unique(self.operations)
        input_types = _stable_unique(self.input_types)
        output_types = _stable_unique(self.output_types)
        description = self.description.strip() or f"{name} langsys kernel"

        if not name:
            raise ValueError("langsys kernel name must be non-empty")
        if not category:
            raise ValueError(f"{name}: category must be non-empty")
        if not stage:
            raise ValueError(f"{name}: stage must be non-empty")
        if not operations:
            raise ValueError(f"{name}: at least one operation must be advertised")

        object.__setattr__(self, "name", name)
        object.__setattr__(self, "category", category)
        object.__setattr__(self, "stage", stage)
        object.__setattr__(self, "operations", operations)
        object.__setattr__(self, "input_types", input_types)
        object.__setattr__(self, "output_types", output_types)
        object.__setattr__(self, "description", description)
        object.__setattr__(self, "metadata", _copy_jsonish(self.metadata))

    def run(
        self,
        payload: Mapping[str, Any] | None = None,
        **options: Any,
    ) -> dict[str, Any]:
        if payload is not None and not isinstance(payload, Mapping):
            raise TypeError(
                f"{self.name}: payload must be a mapping, got {type(payload).__name__}"
            )

        requested_operation = options.get("operation", self.operations[0])
        if requested_operation is None:
            requested_operation = self.operations[0]
        requested_operation = str(requested_operation)

        diagnostics: list[dict[str, Any]] = []
        status = "ok"
        if requested_operation not in self.operations:
            status = "error"
            diagnostics.append(
                {
                    "severity": "error",
                    "code": "unsupported-operation",
                    "message": (
                        f"{self.name} does not advertise operation "
                        f"{requested_operation!r}"
                    ),
                    "available_operations": list(self.operations),
                }
            )

        normalized_payload = dict(payload or {})
        value: Any = _copy_jsonish(normalized_payload)
        if status == "ok" and self.executor is not None:
            try:
                value = self.executor(requested_operation, normalized_payload, options)
            except (KeyError, TypeError, ValueError) as exc:
                status = "error"
                value = {}
                diagnostics.append({"severity": "error", "code": "invalid-input", "message": str(exc)})
        elif status == "ok":
            value = _default_execute(requested_operation, normalized_payload, options)
        result = {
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
        }
        result["result"] = {
            "status": status,
            "operation": requested_operation,
            "value": _copy_jsonish(value),
            "diagnostics": diagnostics,
        }
        return result

    @property
    def contract(self) -> dict[str, Any]:
        return _copy_jsonish(self.metadata.get("contract", {}))

    @property
    def algorithm(self) -> str:
        return str(self.contract.get("algorithm", self.name.rsplit(".", 1)[-1]))

    @property
    def complexity(self) -> str:
        return str(self.contract.get("complexity", "O(n)"))

    @property
    def advertisement(self) -> dict[str, Any]:
        operation_contracts = self.contract.get("operation_contracts", {})
        metadata = {
            "layer": "langsys",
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
                "operation_contracts": _copy_jsonish(operation_contracts),
            },
            "resources": {"memory_mb": 64, "compute_intensity": "medium"},
            "endpoints": {},
            "metadata": metadata,
        }

    def main(self, argv: Sequence[str] | None = None) -> int:
        payload, options = parse_kernel_argv(argv)
        print(json.dumps(self.run(payload, **options), sort_keys=True))
        return 0


def _coerce_scalar(text: str) -> Any:
    lower = text.lower()
    if lower == "true":
        return True
    if lower == "false":
        return False
    if lower == "null":
        return None
    try:
        if text.startswith(("0x", "-0x", "+0x")):
            return int(text, 16)
        return int(text)
    except ValueError:
        pass
    try:
        return float(text)
    except ValueError:
        return text


def _parse_key_value(token: str) -> tuple[str, Any]:
    key, _, raw_value = token.partition("=")
    key = key.strip()
    if not key:
        raise ValueError(f"invalid kernel option {token!r}: missing key")
    if not _:
        return key, True
    raw_value = raw_value.strip()
    if not raw_value:
        return key, ""
    if raw_value[:1] in "{[":
        try:
            return key, json.loads(raw_value)
        except json.JSONDecodeError:
            return key, raw_value
    return key, _coerce_scalar(raw_value)


def parse_kernel_argv(
    argv: Sequence[str] | None,
) -> tuple[dict[str, Any], dict[str, Any]]:
    payload: dict[str, Any] = {}
    options: dict[str, Any] = {}
    arguments = list(argv or [])

    for token in arguments:
        if not token:
            continue
        if token.startswith("@"):
            with open(token[1:], "r", encoding="utf-8") as handle:
                loaded = json.load(handle)
            if not isinstance(loaded, Mapping):
                raise ValueError(
                    f"{token}: JSON payload file must contain an object"
                )
            payload.update({str(key): value for key, value in loaded.items()})
            continue
        if token[:1] in "{[":
            loaded = json.loads(token)
            if isinstance(loaded, Mapping):
                payload.update({str(key): value for key, value in loaded.items()})
                continue
            options.setdefault("args", []).append(loaded)
            continue
        key, value = _parse_key_value(token)
        if key == "operation":
            options[key] = value
        else:
            payload[key] = value

    return payload, options


def make_kernel(
    name: str,
    *,
    category: str,
    stage: str,
    operations: tuple[str, ...],
    input_types: tuple[str, ...],
    output_types: tuple[str, ...],
    description: str,
    metadata: Mapping[str, Any] | None = None,
    executor: Callable[[str, Mapping[str, Any], Mapping[str, Any]], Any] | None = None,
) -> LangsysKernel:
    merged_metadata = dict(metadata or {})
    from ._catalog import contract_for

    merged_metadata.setdefault("contract", contract_for(name, operations))
    return LangsysKernel(
        name=name,
        category=category,
        stage=stage,
        operations=operations,
        input_types=input_types,
        output_types=output_types,
        description=description,
        metadata=merged_metadata,
        executor=executor,
    )
