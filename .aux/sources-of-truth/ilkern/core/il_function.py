"""ILKERN core kernel: function container."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _make_function(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = as_mapping(data)
    function.setdefault("name", function.get("name", payload.get("name", "anonymous")))
    function.setdefault("blocks", as_list(function.get("blocks", payload.get("blocks", []))))
    function.setdefault("locals", as_list(function.get("locals", payload.get("locals", []))))
    function.setdefault("entry", function.get("entry", payload.get("entry", "entry")))
    return {"function": function}


def _set_entry(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = as_mapping(data)
    function["entry"] = payload.get("entry", function.get("entry", "entry"))
    return {"function": function}


def _add_block(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = as_mapping(data)
    block = payload.get("block")
    if block is not None:
        function.setdefault("blocks", []).append(block)
    return {"function": function}


def _add_local(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = as_mapping(data)
    local = payload.get("local")
    if local is not None:
        function.setdefault("locals", []).append(local)
    return {"function": function}


def _describe_signature(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = as_mapping(data)
    return {
        "name": function.get("name"),
        "entry": function.get("entry"),
        "locals": as_list(function.get("locals", [])),
        "blocks": [as_mapping(block).get("name") for block in as_list(function.get("blocks", []))],
    }


KERNEL = make_kernel(
    "ilkern.core.il_function",
    category="core",
    stage="representation",
    operations=("make_function", "set_entry", "add_block", "add_local", "describe_signature"),
    input_types=("function_spec", "block", "local"),
    output_types=("il_function", "signature"),
    description="Create function containers that later projections can use for HIL, MIR, LIR, or OOP layouts.",
    metadata={"dependencies": ["domainlet.fekern.ast.schema", "domainlet.langsys.generator.trampoline_gen", "domainlet.bekern.codegen.calling_convention"]},
    executor=dispatched(
        {
            "make_function": _make_function,
            "set_entry": _set_entry,
            "add_block": _add_block,
            "add_local": _add_local,
            "describe_signature": _describe_signature,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
