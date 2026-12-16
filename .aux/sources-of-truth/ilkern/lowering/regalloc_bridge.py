"""ILKERN lowering kernel: register-allocation bridge to bekern."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.regalloc.linear_scan import KERNEL as BEKERN_LINEAR_SCAN
from domainlet.bekern.regalloc.graph_coloring import KERNEL as BEKERN_GRAPH_COLORING
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _compute_live_intervals(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_LINEAR_SCAN.run({"data": data}, operation="compute_live_intervals")
    return {"live_intervals": result["result"]}


def _linear_scan(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_LINEAR_SCAN.run({"data": data}, operation="scan_allocate")
    return {"allocation": result["result"]}


def _graph_color(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_GRAPH_COLORING.run({"data": data}, operation="color_graph")
    return {"allocation": result["result"]}


def _describe_registers(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"data": as_mapping(data), "linear_scan": BEKERN_LINEAR_SCAN.advertisement, "graph_coloring": BEKERN_GRAPH_COLORING.advertisement}


KERNEL = make_kernel(
    "ilkern.lowering.regalloc_bridge",
    category="lowering",
    stage="backend",
    operations=("compute_live_intervals", "linear_scan", "graph_color", "describe_registers"),
    input_types=("lir_function", "live_ranges"),
    output_types=("allocation", "regclass"),
    description="Allocate registers for ILKERN LIR via bekern register allocators.",
    metadata={"dependencies": ["domainlet.bekern.regalloc.linear_scan", "domainlet.bekern.regalloc.graph_coloring"]},
    executor=dispatched(
        {
            "compute_live_intervals": _compute_live_intervals,
            "linear_scan": _linear_scan,
            "graph_color": _graph_color,
            "describe_registers": _describe_registers,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
