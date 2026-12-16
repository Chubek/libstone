"""ILKERN frontend kernel: project fekern semantic facts into IL metadata."""

from __future__ import annotations

from collections.abc import Iterable
from typing import Any, Mapping

from domainlet.fekern.semantic.constant_evaluation import KERNEL as CONSTANT_EVALUATION
from domainlet.fekern.semantic.effect_analysis import KERNEL as EFFECT_ANALYSIS
from domainlet.fekern.semantic.name_resolution import KERNEL as NAME_RESOLUTION
from domainlet.fekern.semantic.type_check import KERNEL as TYPE_CHECK
from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


_SEMANTIC_KERNELS = (NAME_RESOLUTION, TYPE_CHECK, EFFECT_ANALYSIS, CONSTANT_EVALUATION)


def _walk_nodes(node: Any) -> Iterable[dict[str, Any]]:
    if isinstance(node, Mapping):
        current = as_mapping(node)
        yield current
        for value in current.values():
            yield from _walk_nodes(value)
    elif isinstance(node, list | tuple):
        for item in node:
            yield from _walk_nodes(item)


def _collect_bindings(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    ast = request.get("ast", request)
    symbols: dict[str, dict[str, Any]] = {}
    references: list[dict[str, Any]] = []
    for node in _walk_nodes(ast):
        name = node.get("name")
        kind = str(node.get("kind", node.get("type", "")))
        if isinstance(name, str) and name:
            symbols.setdefault(name, {"name": name, "definitions": [], "references": []})
            record = {"kind": kind or "Unknown", "span": node.get("span")}
            if kind.lower() in {"identifier", "name", "ref", "reference"}:
                symbols[name]["references"].append(record)
                references.append({"name": name, **record})
            else:
                symbols[name]["definitions"].append(record)
    return {"symbol_table": sorted(symbols.values(), key=lambda item: item["name"]), "references": references}


def _project_semantic_diagnostics(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    diagnostics = []
    for raw in as_list(request.get("diagnostics", [])):
        item = as_mapping(raw)
        diagnostics.append({
            "severity": str(item.get("severity", "error")),
            "code": str(item.get("code", "semantic")),
            "message": str(item.get("message", item)),
            "path": item.get("path", ()),
        })
    return {"diagnostics": diagnostics, "error_count": sum(1 for item in diagnostics if item["severity"] == "error")}


def _describe_semantic_frontend(_data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {
        "semantic_kernels": [kernel.advertisement for kernel in _SEMANTIC_KERNELS],
        "feeds": ["ilkern.typed.typed_ir", "ilkern.analysis.dataflow_facts", "ilkern.lowering.semantic_bridge"],
    }


KERNEL = make_kernel(
    "ilkern.frontend.semantic_import",
    category="frontend",
    stage="semantic",
    operations=("collect_bindings", "project_semantic_diagnostics", "describe_semantic_frontend"),
    input_types=("ast", "semantic_diagnostics"),
    output_types=("symbol_table", "diagnostics", "semantic_contract"),
    description="Normalize fekern semantic results into ILKERN symbol and diagnostic metadata.",
    metadata={
        "dependencies": [
            "domainlet.fekern.semantic.name_resolution",
            "domainlet.fekern.semantic.type_check",
            "domainlet.fekern.semantic.effect_analysis",
            "domainlet.fekern.semantic.constant_evaluation",
        ]
    },
    executor=dispatched(
        {
            "collect_bindings": _collect_bindings,
            "project_semantic_diagnostics": _project_semantic_diagnostics,
            "describe_semantic_frontend": _describe_semantic_frontend,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
