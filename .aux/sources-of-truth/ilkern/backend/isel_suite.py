"""ILKERN backend kernel: instruction selection and late machine rewrites."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.isel.instruction_combine import KERNEL as BEKERN_COMBINE
from domainlet.bekern.isel.instruction_selection import KERNEL as BEKERN_ISEL
from domainlet.bekern.isel.optimal_tiling import KERNEL as BEKERN_TILING
from domainlet.bekern.isel.tree_pattern_sel import KERNEL as BEKERN_BURS
from domainlet.bekern.isel.universal import solve_universal
from domainlet.bekern.peephole.peephole_optimizer import KERNEL as BEKERN_PEEPHOLE
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _select_burs(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    payload = as_mapping(data)
    return {"machine_ir": BEKERN_BURS.run(payload, operation="tree_match")["result"]}


def _cover_dag(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    payload = as_mapping(data)
    return {"cover": BEKERN_TILING.run(payload, operation="cover_optimally")["result"]}


def _select_universal(data: Any, _payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    payload = as_mapping(data)
    program = as_mapping(payload.get("program", payload))
    result = solve_universal(
        program,
        payload.get("matches") if isinstance(payload.get("matches"), list) else None,
        patterns=payload.get("patterns") if isinstance(payload.get("patterns"), (list, dict)) else None,
        locations=payload.get("locations") if isinstance(payload.get("locations"), list) else None,
        optimize=str(options.get("optimize", payload.get("optimize", "execution"))),
        timeout_ms=int(options["timeout_ms"]) if options.get("timeout_ms") is not None else None,
    )
    return {"machine_ir": result}


def _peephole(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    payload = as_mapping(data)
    return {"machine_ir": BEKERN_PEEPHOLE.run(payload, operation="apply_rules")["result"]}


def _fuse_superinstructions(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    payload = as_mapping(data)
    return {"machine_ir": BEKERN_COMBINE.run(payload, operation="combine_ops")["result"]}


def _select_pipeline(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    source = as_mapping(data)
    selected = BEKERN_ISEL.run(source, operation="select_instructions")["result"]
    value = selected.get("value", {}) if isinstance(selected, Mapping) else {}
    peephole_input = value if isinstance(value, Mapping) else source
    optimized = _peephole(peephole_input, payload, options)["machine_ir"]
    combined_value = optimized.get("value", {}) if isinstance(optimized, Mapping) else {}
    combined = _fuse_superinstructions(combined_value if isinstance(combined_value, Mapping) else peephole_input, payload, options)
    return {"selected": selected, "optimized": optimized, "combined": combined["machine_ir"]}


KERNEL = make_kernel(
    "ilkern.backend.isel_suite",
    category="backend",
    stage="selection",
    operations=("select_burs", "cover_dag", "select_universal", "peephole", "fuse_superinstructions", "select_pipeline"),
    input_types=("ir_tree", "ir_dag", "machine_ir", "rewrite_rules"),
    output_types=("machine_ir", "tile_cover", "universal_selection"),
    description="Expose BURS, DAG covering, Universal ISel, peepholes, and superinstructions as ILKERN operations.",
    metadata={
        "dependencies": [
            "domainlet.bekern.isel.tree_pattern_sel",
            "domainlet.bekern.isel.optimal_tiling",
            "domainlet.bekern.isel.universal",
            "domainlet.bekern.peephole.peephole_optimizer",
            "domainlet.bekern.isel.instruction_combine",
        ]
    },
    executor=dispatched(
        {
            "select_burs": _select_burs,
            "cover_dag": _cover_dag,
            "select_universal": _select_universal,
            "peephole": _peephole,
            "fuse_superinstructions": _fuse_superinstructions,
            "select_pipeline": _select_pipeline,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
