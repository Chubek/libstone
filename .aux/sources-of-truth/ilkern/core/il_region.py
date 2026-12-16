"""ILKERN core kernel: nested region / MLIR-style container."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _make_region(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    region = as_mapping(data)
    region.setdefault("name", region.get("name", payload.get("name", "region")))
    region.setdefault("blocks", as_list(region.get("blocks", payload.get("blocks", []))))
    region.setdefault("children", as_list(region.get("children", payload.get("children", []))))
    return {"region": region}


def _add_block(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    region = as_mapping(data)
    block = payload.get("block")
    if block is not None:
        region.setdefault("blocks", []).append(block)
    return {"region": region}


def _nest_region(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    region = as_mapping(data)
    child = payload.get("child")
    if child is not None:
        region.setdefault("children", []).append(child)
    return {"region": region}


def _list_regions(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    region = as_mapping(data)
    children = as_list(region.get("children", []))
    return {
        "regions": [as_mapping(child).get("name") for child in children],
        "blocks": [as_mapping(block).get("name") for block in as_list(region.get("blocks", []))],
    }


KERNEL = make_kernel(
    "ilkern.core.il_region",
    category="core",
    stage="representation",
    operations=("make_region", "add_block", "nest_region", "list_regions"),
    input_types=("region_spec", "block", "child_region"),
    output_types=("il_region", "region_descriptor"),
    description="Create and nest regions for MLIR-like and OOP control-flow compositions.",
    metadata={"dependencies": ["domainlet.fekern.ast.normalization", "domainlet.langsys.transformer.outlining", "domainlet.bekern.layout.block_placement"]},
    executor=dispatched(
        {
            "make_region": _make_region,
            "add_block": _add_block,
            "nest_region": _nest_region,
            "list_regions": _list_regions,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
