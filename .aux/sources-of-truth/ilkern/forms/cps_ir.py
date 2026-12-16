"""ILKERN form kernel: continuation-passing style conversion."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.interp.cps_eval import KERNEL as LANGSYS_CPS


def _to_cps(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    continuations: list[dict[str, Any]] = []
    calls: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        function_name = str(function.get("name", "anonymous"))
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            block_name = str(block.get("name", "entry"))
            continuation = f"k_{function_name}_{block_name}"
            continuations.append(
                {
                    "name": continuation,
                    "params": as_list(block.get("params", [])),
                    "body": as_list(block.get("instructions", [])),
                    "successors": as_list(block.get("successors", [])),
                }
            )
            for successor in as_list(block.get("successors", [])):
                calls.append({"from": continuation, "to": f"k_{function_name}_{successor}", "args": []})
    cps_eval = LANGSYS_CPS.run({"continuations": continuations}, operation=LANGSYS_CPS.operations[0])["result"]
    return {"module": {"profile": "cps", "continuations": continuations, "calls": calls}, "langsys_cps": cps_eval}


def _defunctionalize(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    tags = []
    dispatch = {}
    for index, raw_continuation in enumerate(as_list(module.get("continuations", []))):
        continuation = as_mapping(raw_continuation)
        tag = str(continuation.get("name", f"k{index}"))
        tags.append(tag)
        dispatch[tag] = {"case": index, "body": continuation.get("body", [])}
    return {"tags": tags, "dispatch": dispatch}


def _inline_continuations(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    continuations = {str(item.get("name")): as_mapping(item) for item in as_list(module.get("continuations", [])) if isinstance(item, Mapping)}
    calls = []
    for raw_call in as_list(module.get("calls", [])):
        call = as_mapping(raw_call)
        target = continuations.get(str(call.get("to")))
        calls.append({**call, "inlined_body": target.get("body", []) if target else []})
    return {"module": {**module, "calls": calls}, "inlined": len(calls)}


KERNEL = make_kernel(
    "ilkern.forms.cps_ir",
    category="form",
    stage="middle",
    operations=("to_cps", "defunctionalize", "inline_continuations"),
    input_types=("il_module", "anf_module"),
    output_types=("cps_module", "dispatch_table"),
    description="Represent ILKERN control flow as explicit continuations.",
    metadata={"dependencies": ["domainlet.langsys.interp.cps_eval"]},
    executor=dispatched(
        {
            "to_cps": _to_cps,
            "defunctionalize": _defunctionalize,
            "inline_continuations": _inline_continuations,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
