"""ILKERN lowering kernel: SSA construction bridge to langsys."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.analyzer.cfg import CFG, DominanceFrontier, DominatorTree, SSABuilder
from domainlet.langsys.ir.ssa_builder import KERNEL as LANGSYS_SSA_KERNEL
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _make_langsys_cfg(data: Any) -> CFG:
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
    return cfg


def _build_ssa(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    cfg = _make_langsys_cfg(data)
    dom = DominatorTree(cfg)
    frontier = DominanceFrontier(cfg, dom)
    ssa = SSABuilder(cfg, dom, frontier).build()
    langsys_result = LANGSYS_SSA_KERNEL.run({"data": data}, operation="build_ssa")
    return {
        "nodes": list(ssa.blocks),
        "entry": ssa.entry_label,
        "langsys": langsys_result["result"],
    }


def _insert_phi(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    phi = payload.get("phi")
    if phi is not None:
        module.setdefault("phis", []).append(phi)
    return {"module": module}


def _rename_values(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": ensure_module(data), "renamed": True}


def _destructure_ssa(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": ensure_module(data), "destructured": True}


KERNEL = make_kernel(
    "ilkern.lowering.ssa_builder",
    category="lowering",
    stage="ssa",
    operations=("build_ssa", "insert_phi", "rename_values", "destructure_ssa"),
    input_types=("il_module", "cfg"),
    output_types=("ssa_module", "ssa_cfg"),
    description="Project ILKERN CFGs into langsys-backed SSA form.",
    metadata={"dependencies": ["domainlet.langsys.analyzer.cfg", "domainlet.langsys.ir.ssa_builder", "domainlet.fekern.semantic.scope_analysis"]},
    executor=dispatched(
        {
            "build_ssa": _build_ssa,
            "insert_phi": _insert_phi,
            "rename_values": _rename_values,
            "destructure_ssa": _destructure_ssa,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
