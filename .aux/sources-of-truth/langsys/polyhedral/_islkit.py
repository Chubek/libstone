"""Shared ISL-backed helpers for polyhedral langsys kernels."""

from __future__ import annotations

from collections.abc import Callable, Mapping, Sequence
from typing import Any

import islpy as isl

from domainlet.langsys._kernelkit import LangsysKernel, _copy_jsonish
from domainlet.langsys._catalog import contract_for

Handler = Callable[[Mapping[str, Any], Mapping[str, Any]], Mapping[str, Any]]


class PolyhedralError(ValueError):
    """Raised when a polyhedral payload cannot be represented in ISL."""


def _ctx() -> isl.Context:
    return isl.DEFAULT_CONTEXT


def parse_union_set(value: Any, *, key: str = "domain") -> isl.UnionSet:
    if not isinstance(value, str) or not value.strip():
        raise PolyhedralError(f"{key} must be a non-empty ISL union set string")
    try:
        return isl.UnionSet.read_from_str(_ctx(), value)
    except Exception as exc:  # islpy raises implementation-specific errors.
        raise PolyhedralError(f"{key} is not a valid ISL union set: {exc}") from exc


def parse_union_map(value: Any, *, key: str = "map") -> isl.UnionMap:
    if not isinstance(value, str) or not value.strip():
        raise PolyhedralError(f"{key} must be a non-empty ISL union map string")
    try:
        return isl.UnionMap.read_from_str(_ctx(), value)
    except Exception as exc:
        raise PolyhedralError(f"{key} is not a valid ISL union map: {exc}") from exc


def parse_optional_union_set(
    payload: Mapping[str, Any], key: str
) -> isl.UnionSet | None:
    value = payload.get(key)
    if value in (None, ""):
        return None
    return parse_union_set(value, key=key)


def parse_optional_union_map(
    payload: Mapping[str, Any], key: str
) -> isl.UnionMap | None:
    value = payload.get(key)
    if value in (None, ""):
        return None
    return parse_union_map(value, key=key)


def parse_union_maps(
    payload: Mapping[str, Any], key: str
) -> list[isl.UnionMap]:
    value = payload.get(key, [])
    if isinstance(value, str):
        value = [value]
    if not isinstance(value, Sequence):
        raise PolyhedralError(f"{key} must be a union-map string or list of strings")
    maps: list[isl.UnionMap] = []
    for index, item in enumerate(value):
        maps.append(parse_union_map(item, key=f"{key}[{index}]"))
    return maps


def union_maps(maps: Sequence[isl.UnionMap]) -> isl.UnionMap | None:
    if not maps:
        return None
    result = maps[0]
    for item in maps[1:]:
        result = result.union(item)
    return result.coalesce()


def maybe_restrict_domain(
    relation: isl.UnionMap, domain: isl.UnionSet | None
) -> isl.UnionMap:
    return relation.intersect_domain(domain).coalesce() if domain is not None else relation


def maybe_gist_set(
    value: isl.UnionSet, context: isl.UnionSet | None
) -> isl.UnionSet:
    return value.gist_params(context.params()).coalesce() if context is not None else value


def maybe_gist_map(
    value: isl.UnionMap, context: isl.UnionSet | None
) -> isl.UnionMap:
    return value.gist_params(context.params()).coalesce() if context is not None else value


def strmap(value: Mapping[str, Any]) -> dict[str, Any]:
    return {str(key): _copy_jsonish(item) for key, item in value.items()}


class IslKernel(LangsysKernel):
    """Langsys kernel that computes its value through an ISL-backed handler."""

    def __init__(
        self,
        name: str,
        *,
        category: str,
        stage: str,
        operations: tuple[str, ...],
        input_types: tuple[str, ...],
        output_types: tuple[str, ...],
        description: str,
        handler: Handler,
        metadata: Mapping[str, Any] | None = None,
    ) -> None:
        merged_metadata = dict(metadata or {})
        contract = contract_for(name, operations)
        contract["backend"] = "islpy"
        contract["complexity"] = "ISL-dependent"
        merged_metadata.setdefault("contract", contract)
        merged_metadata.setdefault("backend", "islpy")
        super().__init__(
            name=name,
            category=category,
            stage=stage,
            operations=operations,
            input_types=input_types,
            output_types=output_types,
            description=description,
            metadata=merged_metadata,
        )
        object.__setattr__(self, "_handler", handler)

    def run(
        self,
        payload: Mapping[str, Any] | None = None,
        **options: Any,
    ) -> dict[str, Any]:
        if payload is not None and not isinstance(payload, Mapping):
            raise TypeError(
                f"{self.name}: payload must be a mapping, got {type(payload).__name__}"
            )

        normalized_payload = dict(payload or {})
        requested_operation = str(options.get("operation", self.operations[0]))
        diagnostics: list[dict[str, Any]] = []
        status = "ok"
        value: Mapping[str, Any] = {}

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
        else:
            try:
                value = self._handler(
                    normalized_payload,
                    {"operation": requested_operation, **options},
                )
            except PolyhedralError as exc:
                status = "error"
                diagnostics.append(
                    {
                        "severity": "error",
                        "code": "invalid-polyhedral-input",
                        "message": str(exc),
                    }
                )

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
                "operation": requested_operation,
                "value": _copy_jsonish(strmap(value)),
                "diagnostics": diagnostics,
            },
        }


def make_isl_kernel(
    name: str,
    *,
    operations: tuple[str, ...],
    input_types: tuple[str, ...],
    output_types: tuple[str, ...],
    description: str,
    handler: Handler,
    stage: str = "analysis",
    metadata: Mapping[str, Any] | None = None,
) -> IslKernel:
    return IslKernel(
        name,
        category="polyhedral",
        stage=stage,
        operations=operations,
        input_types=input_types,
        output_types=output_types,
        description=description,
        handler=handler,
        metadata=metadata,
    )

