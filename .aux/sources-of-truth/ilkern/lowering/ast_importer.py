"""ILKERN lowering kernel: import fekern ASTs into a neutral IL shape."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.ast.visitor import is_node, walk
from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _import_ast(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    ast = as_mapping(data)
    nodes = [dict(node) for node in walk(ast)] if is_node(ast) else []
    return {"hir": {"root": ast, "nodes": nodes, "count": len(nodes)}}


def _map_kind(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    ast = as_mapping(data)
    mapping = as_mapping(payload.get("mapping", {}))
    nodes = [dict(node) for node in walk(ast)] if is_node(ast) else []
    mapped = [
        {
            "kind": node.get("kind"),
            "ilkern_op": mapping.get(str(node.get("kind")), str(node.get("kind"))),
        }
        for node in nodes
    ]
    return {"mapping": mapped}


def _attach_source(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    source = payload.get("source")
    if source is not None:
        module["source"] = source
    return {"module": module}


def _emit_hir(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    ast = as_mapping(data)
    nodes = [dict(node) for node in walk(ast)] if is_node(ast) else []
    functions = [
        {"name": node.get("name", "fn"), "source_ast": node}
        for node in nodes
        if node.get("kind") in {"function", "func", "method", "lambda"}
    ]
    return {"module": {"functions": functions, "source_nodes": len(nodes)}}


KERNEL = make_kernel(
    "ilkern.lowering.ast_importer",
    category="lowering",
    stage="frontend",
    operations=("import_ast", "map_kind", "attach_source", "emit_hir"),
    input_types=("fekern_ast", "source_text"),
    output_types=("hir", "mapping", "il_module"),
    description="Import mapping-based fekern ASTs into an ILKERN-compatible neutral HIR.",
    metadata={"dependencies": ["domainlet.fekern.ast.visitor", "domainlet.fekern.ast.schema", "domainlet.langsys.ir.cfg_builder"]},
    executor=dispatched(
        {
            "import_ast": _import_ast,
            "map_kind": _map_kind,
            "attach_source": _attach_source,
            "emit_hir": _emit_hir,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
