"""Shared helpers for bekern compiler backend kernels."""

from __future__ import annotations

import json
import importlib
from collections.abc import Sequence
from copy import deepcopy
from dataclasses import dataclass, field
from typing import Any, Mapping, Callable

from ._engine import BackendInputError, execute


@dataclass(frozen=True)
class BekernKernel:
    name: str
    category: str
    stage: str
    operations: tuple[str, ...]
    input_types: tuple[str, ...]
    output_types: tuple[str, ...]
    description: str
    metadata: dict[str, Any] = field(default_factory=dict)
    executor: Callable[[str, Mapping[str, Any], Mapping[str, Any]], dict[str, Any]] | None = field(default=None, repr=False, compare=False)

    def __post_init__(self) -> None:
        name = self.name.strip()
        category = self.category.strip()
        stage = self.stage.strip()
        description = self.description.strip()
        operations = tuple(dict.fromkeys(item.strip() for item in self.operations if item.strip()))
        input_types = tuple(dict.fromkeys(item.strip() for item in self.input_types if item.strip()))
        output_types = tuple(dict.fromkeys(item.strip() for item in self.output_types if item.strip()))
        if not name:
            raise ValueError("BEKERN kernel name must be non-empty")
        if not category or not stage:
            raise ValueError(f"{name}: category and stage must be non-empty")
        if not operations:
            raise ValueError(f"{name}: at least one operation must be advertised")
        if not description:
            raise ValueError(f"{name}: description must be non-empty")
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
            raise TypeError(
                f"{self.name}: payload must be a mapping, got {type(payload).__name__}"
            )
        requested = options.get("operation", self.operations[0])
        requested_operation = self.operations[0] if requested is None else str(requested)
        diagnostics: list[dict[str, Any]] = []
        status = "ok"
        value: dict[str, Any]
        if requested_operation not in self.operations:
            status = "error"
            value = {}
            diagnostics.append({
                "severity": "error",
                "code": "unsupported-operation",
                "message": f"{self.name} does not advertise operation {requested_operation!r}",
                "available_operations": list(self.operations),
            })
        else:
            try:
                if self.executor is not None:
                    value = self.executor(requested_operation, dict(payload or {}), options)
                else:
                    module = None
                    if self.name.startswith("bekern."):
                        try:
                            module = importlib.import_module(
                                f".{self.name.removeprefix('bekern.')}", __package__
                            )
                        except ModuleNotFoundError:
                            pass
                    module_runner = getattr(module, "run", None) if module is not None else None
                    if callable(module_runner):
                        value = module_runner(self, requested_operation, dict(payload or {}), options)
                    else:
                        value = execute(self, requested_operation, dict(payload or {}), options)
            except (BackendInputError, KeyError, OverflowError, TypeError, ValueError) as exc:
                status = "error"
                value = {}
                diagnostics.append({
                    "severity": "error",
                    "code": "invalid-input",
                    "message": str(exc),
                })
        result = {
            "kernel": self.name,
            "category": self.category,
            "stage": self.stage,
            "operations": list(self.operations),
            "input_types": list(self.input_types),
            "output_types": list(self.output_types),
            "description": self.description,
            "metadata": deepcopy(self.metadata),
            "payload": deepcopy(dict(payload or {})),
            "options": deepcopy(dict(options)),
        }
        result["result"] = {
            "status": status,
            "operation": requested_operation,
            "value": value,
            "diagnostics": diagnostics,
        }
        return result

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
            "layer": "bekern",
            "category": self.category,
            "stage": self.stage,
            "operations": list(self.operations),
            **deepcopy(self.metadata),
        }
        return {
            "name": self.name,
            "version": "1.0.0",
            "capabilities": {
                "operations": list(self.operations),
                "input_types": list(self.input_types),
                "output_types": list(self.output_types),
            },
            "resources": {"memory_mb": 64, "compute_intensity": "medium"},
            "endpoints": {},
            "metadata": metadata,
        }

    def main(self, argv: Sequence[str] | None = None) -> int:
        payload, options = parse_kernel_argv(argv)
        print(json.dumps(self.run(payload, **options), sort_keys=True))
        return 0

    @property
    def architecture(self) -> dict[str, Any]:
        """Canonical ISA/register description, or an empty mapping."""
        value = self.metadata.get("architecture", {})
        return deepcopy(value) if isinstance(value, dict) else {}

    @property
    def registers(self) -> dict[str, Any]:
        return dict(self.architecture.get("registers", {}))

    @property
    def register_classes(self) -> dict[str, Any]:
        return dict(self.architecture.get("register_classes", {}))

    @property
    def isa(self) -> str | None:
        value = self.architecture.get("isa")
        return str(value) if value is not None else None


def _coerce_scalar(text: str) -> Any:
    lower = text.lower()
    if lower == "true":
        return True
    if lower == "false":
        return False
    if lower == "null":
        return None
    integer: Any = None
    try:
        integer = int(text, 16) if text.startswith(("0x", "-0x", "+0x")) else int(text)
    except ValueError:
        integer = None
    if integer is not None:
        return integer
    try:
        return float(text)
    except ValueError:
        return text


def parse_kernel_argv(argv: Sequence[str] | None) -> tuple[dict[str, Any], dict[str, Any]]:
    """Parse executor arguments into a payload and kernel options."""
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
                payload.setdefault("args", []).append(loaded)
            continue
        key, separator, raw_value = token.partition("=")
        key = key.strip()
        if not key:
            raise ValueError(f"invalid kernel argument {token!r}: missing key")
        value = _coerce_scalar(raw_value.strip()) if separator else True
        if key == "operation":
            options[key] = value
        else:
            payload[key] = value
    return payload, options


def make_bekern_kernel(
    name: str,
    *,
    category: str,
    stage: str,
    operations: tuple[str, ...],
    input_types: tuple[str, ...],
    output_types: tuple[str, ...],
    description: str,
    metadata: Mapping[str, Any] | None = None,
    executor: Callable[[str, Mapping[str, Any], Mapping[str, Any]], dict[str, Any]] | None = None,
) -> BekernKernel:
    # Architecture kernels carry their canonical ISA/register metadata in
    # ``_arch_specs``.  Merge it automatically so every existing kernel module
    # becomes discoverable without hand-maintaining duplicate tables.
    merged_metadata = dict(metadata or {})
    from ._catalog import contract_for

    merged_metadata.setdefault("contract", contract_for(name, operations))
    if name.startswith("bekern.arch."):
        from .arch._arch_specs import arch_stem, get_arch_spec

        try:
            architecture = get_arch_spec(arch_stem(name))
        except KeyError:
            architecture = None
        if architecture is not None:
            merged_metadata.setdefault("architecture", architecture)
    return BekernKernel(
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
