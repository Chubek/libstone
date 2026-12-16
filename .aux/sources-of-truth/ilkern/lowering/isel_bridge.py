"""ILKERN lowering kernel: instruction-selection bridge to bekern."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.isel.instruction_selection import KERNEL as BEKERN_ISEL
from domainlet.bekern.isel.legalization import KERNEL as BEKERN_LEGALIZATION
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _match_patterns(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_ISEL.run({"data": data}, operation="match_patterns")
    return {"patterns": result["result"]}


def _select_instructions(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_ISEL.run({"data": data}, operation="select_instructions")
    return {"machine_ir": result["result"]}


def _legalize(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_LEGALIZATION.run({"data": data}, operation="legalize_ir")
    return {"machine_ir": result["result"]}


def _describe_target(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"target": as_mapping(data), "isel": BEKERN_ISEL.advertisement}


KERNEL = make_kernel(
    "ilkern.lowering.isel_bridge",
    category="lowering",
    stage="backend",
    operations=("match_patterns", "select_instructions", "legalize", "describe_target"),
    input_types=("lir_dag", "target_description"),
    output_types=("machine_ir", "patterns"),
    description="Select and legalize ILKERN DAGs through bekern instruction-selection kernels.",
    metadata={"dependencies": ["domainlet.bekern.isel.instruction_selection", "domainlet.bekern.isel.legalization"]},
    executor=dispatched(
        {
            "match_patterns": _match_patterns,
            "select_instructions": _select_instructions,
            "legalize": _legalize,
            "describe_target": _describe_target,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
