"""ILKERN frontend kernel: bridge fekern AST schemas into IL modules."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.fekern.ast.schema import KERNEL as FEKERN_AST_SCHEMA
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _run_schema(operation: str, payload: Mapping[str, Any]) -> dict[str, Any]:
    return FEKERN_AST_SCHEMA.run(dict(payload), operation=operation)["result"]


def _describe_ast_schema(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    schema_payload = {"specs": request.get("specs", payload.get("specs", []))}
    return {"schema": _run_schema("describe_schema", schema_payload)}


def _build_ast_node(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    schema_payload = {
        "specs": request.get("specs", payload.get("specs", [])),
        "kind": request.get("kind", payload.get("kind", "")),
        "values": request.get("values", payload.get("values", {})),
    }
    return {"ast": _run_schema("build_node", schema_payload)}


def _validate_ast_for_il(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    request = as_mapping(data)
    ast = request.get("ast", payload.get("ast", request))
    schema_payload = {"specs": request.get("specs", payload.get("specs", [])), "ast": ast}
    result = _run_schema("validate_ast", schema_payload)
    return {
        "validation": result,
        "il_seed": {
            "source_ast": ast,
            "functions": [],
            "globals": [],
            "declarations": [],
            "metadata": {"frontend_schema_validated": result.get("status") == "ok"},
        },
    }


KERNEL = make_kernel(
    "ilkern.frontend.ast_schema_import",
    category="frontend",
    stage="ast",
    operations=("describe_ast_schema", "build_ast_node", "validate_ast_for_il"),
    input_types=("ast_schema", "ast"),
    output_types=("schema_descriptor", "ast", "il_module", "diagnostics"),
    description="Bridge fekern AST schema contracts into ILKERN module seeds.",
    metadata={"dependencies": ["domainlet.fekern.ast.schema"]},
    executor=dispatched(
        {
            "describe_ast_schema": _describe_ast_schema,
            "build_ast_node": _build_ast_node,
            "validate_ast_for_il": _validate_ast_for_il,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
