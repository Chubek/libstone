"""ILKERN lowering kernel: build CFG using langsys analysis infrastructure."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.analyzer.cfg import CFG
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _build_cfg(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    entry = str(module.get("entry", "entry"))
    cfg = CFG(entry_label=entry)
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            cfg.get_or_create_block(str(block.get("name", entry)))
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            source = str(block.get("name", entry))
            for successor in as_list(block.get("successors", [])):
                cfg.add_edge(source, str(successor))
    nodes = list(cfg.blocks)
    edges: list[list[str]] = []
    for label, block in cfg.blocks.items():
        for successor in block.successors:
            edges.append([label, successor.label])
    return {"nodes": nodes, "edges": edges, "entry": entry}


def _split_blocks(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    return {"nodes": list(ensure_module(module).get("blocks", [])), "split": True}


def _compute_terminators(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    terminators: list[Any] = []
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            if block.get("terminator") is not None:
                terminators.append(block["terminator"])
    return {"terminators": terminators}


def _add_edge(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    source = payload.get("from")
    target = payload.get("to")
    if source is None or target is None:
        return {"module": module, "added": False}
    module.setdefault("explicit_edges", []).append([source, target])
    return {"module": module, "added": True}


KERNEL = make_kernel(
    "ilkern.lowering.cfg_builder",
    category="lowering",
    stage="middle",
    operations=("build_cfg", "split_blocks", "compute_terminators", "add_edge"),
    input_types=("il_module", "block_sequence"),
    output_types=("cfg", "terminators"),
    description="Build a langsys CFG from ILKERN function blocks.",
    metadata={"dependencies": ["domainlet.langsys.analyzer.cfg", "domainlet.fekern.validation.cfg_validation"]},
    executor=dispatched(
        {
            "build_cfg": _build_cfg,
            "split_blocks": _split_blocks,
            "compute_terminators": _compute_terminators,
            "add_edge": _add_edge,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
