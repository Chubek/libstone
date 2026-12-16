"""ILKERN graph kernel: dominance and critical edges via langsys CFG analysis."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    dispatched,
    ensure_block,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.analyzer.cfg import CFG, DominanceFrontier, DominatorTree
from domainlet.langsys.ir.critical_edges import KERNEL as LANGSYS_CRITICAL_EDGES
from domainlet.langsys.ir.dominator_tree import KERNEL as LANGSYS_DOMINATOR_TREE


def _make_cfg(function: Mapping[str, Any]) -> CFG:
    entry = str(function.get("entry", "entry"))
    cfg = CFG(entry_label=entry)
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        cfg.get_or_create_block(str(block.get("name", entry)))
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        source = str(block.get("name", entry))
        for successor in as_list(block.get("successors", [])):
            cfg.add_edge(source, str(successor))
    return cfg


def _per_function(data: Any) -> list[tuple[str, CFG]]:
    pairs: list[tuple[str, CFG]] = []
    for function in module_functions(data):
        pairs.append((str(function.get("name", "anonymous")), _make_cfg(function)))
    return pairs


def _compute_dominators(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    report: dict[str, Any] = {}
    for name, cfg in _per_function(data):
        dom = DominatorTree(cfg)
        report[name] = {
            "entry": cfg.entry_label,
            "idom": {label: idom for label, idom in dom.idom.items() if idom is not None},
            "children": {
                label: sorted(child for child in children)
                for label, children in dom.dom_children.items()
            },
        }
    langsys_result = LANGSYS_DOMINATOR_TREE.run(
        {"data": data}, operation="compute_dominators"
    )["result"]
    return {"dominators": report, "langsys": langsys_result}


def _compute_frontiers(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    report: dict[str, Any] = {}
    for name, cfg in _per_function(data):
        dom = DominatorTree(cfg)
        frontier = DominanceFrontier(cfg, dom)
        report[name] = {
            label: sorted(frontier[label]) for label in cfg.blocks if frontier[label]
        }
    return {"frontiers": report}


def _critical_edges(data: Any) -> list[dict[str, Any]]:
    edges: list[dict[str, Any]] = []
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        predecessors: dict[str, list[str]] = {}
        successors: dict[str, list[str]] = {}
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            label = str(block.get("name", "entry"))
            targets = [str(item) for item in as_list(block.get("successors", []))]
            successors[label] = targets
            for target in targets:
                predecessors.setdefault(target, []).append(label)
        for label, targets in successors.items():
            if len(targets) <= 1:
                continue
            for target in targets:
                if len(predecessors.get(target, [])) > 1:
                    edges.append(
                        {"function": name, "from": label, "to": target}
                    )
    return edges


def _split_critical_edges(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    critical = _critical_edges(data)
    split_pairs = {(edge["function"], edge["from"], edge["to"]) for edge in critical}
    functions: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        name = str(function.get("name", "anonymous"))
        new_blocks: list[dict[str, Any]] = []
        for raw_block in as_list(function.get("blocks", [])):
            block = ensure_block(raw_block)
            label = str(block.get("name", "entry"))
            successors = [str(item) for item in as_list(block.get("successors", []))]
            if len(successors) <= 1:
                new_blocks.append({**block, "successors": successors})
                continue
            redirected: list[str] = []
            inserted: list[str] = []
            for target in successors:
                if (name, label, target) in split_pairs:
                    middle = f"crit_{label}_{target}"
                    inserted.append(middle)
                    redirected.append(middle)
                    new_blocks.append(
                        {
                            "name": middle,
                            "instructions": [],
                            "successors": [target],
                            "synthetic": "critical_edge_split",
                        }
                    )
                else:
                    redirected.append(target)
            new_blocks.append({**block, "successors": redirected})
        functions.append({**function, "blocks": new_blocks})
    langsys_result = LANGSYS_CRITICAL_EDGES.run(
        {"data": {"critical_edges": critical}}, operation="validate_input"
    )["result"]
    return {
        "module": {**module, "functions": functions},
        "critical_edges": critical,
        "split_count": len(critical),
        "langsys": langsys_result,
    }


def _check_dominance(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    function = str(payload.get("function", "")) or None
    left = str(payload.get("a", payload.get("ancestor", "")))
    right = str(payload.get("b", payload.get("descendant", "")))
    if not left or not right:
        raise ValueError("check_dominance requires 'a' and 'b' block labels")
    answers: dict[str, bool] = {}
    for name, cfg in _per_function(data):
        if function and name != function:
            continue
        dom = DominatorTree(cfg)
        answers[name] = dom.dominates(left, right)
    return {"a": left, "b": right, "dominates": answers}


KERNEL = make_kernel(
    "ilkern.graphs.dominance",
    category="graph",
    stage="analysis",
    operations=("compute_dominators", "compute_frontiers", "split_critical_edges", "check_dominance"),
    input_types=("il_module", "cfg"),
    output_types=("dominator_tree", "frontiers", "il_module"),
    description="Compute dominator trees, frontiers, and split critical edges for ILKERN CFGs.",
    metadata={
        "dependencies": [
            "domainlet.langsys.analyzer.cfg",
            "domainlet.langsys.ir.dominator_tree",
            "domainlet.langsys.ir.critical_edges",
        ]
    },
    executor=dispatched(
        {
            "compute_dominators": _compute_dominators,
            "compute_frontiers": _compute_frontiers,
            "split_critical_edges": _split_critical_edges,
            "check_dominance": _check_dominance,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
