"""ILKERN graph kernel: natural loop discovery and loop-simplify form."""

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
from domainlet.langsys.analyzer.cfg import CFG, DominatorTree
from domainlet.langsys.ir.loop_nest import KERNEL as LANGSYS_LOOP_NEST
from domainlet.langsys.ir.loop_simplify import KERNEL as LANGSYS_LOOP_SIMPLIFY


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


def _loops_of(function: Mapping[str, Any]) -> list[dict[str, Any]]:
    cfg = _make_cfg(function)
    dom = DominatorTree(cfg)
    loops: list[dict[str, Any]] = []
    seen: set[tuple[str, str]] = set()
    for label, block in cfg.blocks.items():
        for successor in block.successors:
            target = successor.label
            if (label, target) in seen:
                continue
            if not dom.dominates(target, label):
                continue
            seen.add((label, target))
            body = {target, label}
            stack = [label]
            while stack:
                current = stack.pop()
                for predecessor in cfg.blocks[current].predecessors:
                    if predecessor.label not in body:
                        body.add(predecessor.label)
                        stack.append(predecessor.label)
            loops.append(
                {
                    "header": target,
                    "back_edge": [label, target],
                    "body": sorted(body),
                    "latch": label,
                }
            )
    return loops


def _discover_loops(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    report: dict[str, Any] = {}
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        report[name] = _loops_of(function)
    langsys_result = LANGSYS_LOOP_NEST.run({"data": data}, operation="discover_loops")["result"]
    return {"loops": report, "total": sum(len(loops) for loops in report.values()), "langsys": langsys_result}


def _build_loop_forest(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    forest: dict[str, Any] = {}
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        loops = _loops_of(function)
        cfg = _make_cfg(function)
        dom = DominatorTree(cfg)
        headers = {loop["header"]: loop for loop in loops}
        children: dict[str, list[str]] = {header: [] for header in headers}
        roots: list[str] = []
        for header, loop in headers.items():
            parent = None
            for other_header, other_loop in headers.items():
                if other_header == header:
                    continue
                if other_header in loop["body"] and dom.dominates(other_header, header):
                    parent = other_header if parent is None or dom.dominates(parent, other_header) else parent
            if parent is None:
                roots.append(header)
            else:
                children[parent].append(header)
        for header in children:
            children[header].sort()
        forest[name] = {"roots": sorted(roots), "children": children, "loops": loops}
    return {"loop_forest": forest}


def _compute_loop_depth(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    depths: dict[str, dict[str, int]] = {}
    for function in module_functions(data):
        name = str(function.get("name", "anonymous"))
        loops = _loops_of(function)
        table: dict[str, int] = {}
        for block in as_list(function.get("blocks", [])):
            label = str(as_mapping(block).get("name", "entry"))
            table[label] = sum(1 for loop in loops if label in loop["body"])
        depths[name] = dict(sorted(table.items()))
    return {"loop_depth": depths}


def _simplify_loop_form(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    functions: list[dict[str, Any]] = []
    notes: list[dict[str, Any]] = []
    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        name = str(function.get("name", "anonymous"))
        loops = _loops_of(function)
        blocks: list[dict[str, Any]] = [
            as_mapping(raw_block) for raw_block in as_list(function.get("blocks", []))
        ]
        predecessors: dict[str, list[str]] = {}
        for block in blocks:
            for successor in as_list(block.get("successors", [])):
                predecessors.setdefault(str(successor), []).append(str(block.get("name", "entry")))
        for loop in loops:
            header = loop["header"]
            outside = [
                predecessor
                for predecessor in predecessors.get(header, [])
                if predecessor not in loop["body"]
            ]
            if len(outside) != 1:
                preheader = f"preheader_{header}"
                blocks.append(
                    {
                        "name": preheader,
                        "instructions": [],
                        "successors": [header],
                        "synthetic": "loop_simplify_preheader",
                    }
                )
                for block in blocks[:-1]:
                    if header in as_list(block.get("successors", [])) and str(
                        block.get("name", "entry")
                    ) not in loop["body"]:
                        block["successors"] = [
                            preheader if item == header else item
                            for item in as_list(block.get("successors", []))
                        ]
                notes.append(
                    {"function": name, "header": header, "preheader_created": preheader}
                )
        functions.append({**function, "blocks": [dict(block) for block in blocks]})
    langsys_result = LANGSYS_LOOP_SIMPLIFY.run(
        {"data": {"loops": [note["header"] for note in notes]}}, operation="validate_input"
    )["result"]
    return {
        "module": {**module, "functions": functions},
        "preheaders": notes,
        "simplified": True,
        "langsys": langsys_result,
    }


KERNEL = make_kernel(
    "ilkern.graphs.loop_nest",
    category="graph",
    stage="analysis",
    operations=("discover_loops", "build_loop_forest", "compute_loop_depth", "simplify_loop_form"),
    input_types=("il_module", "cfg"),
    output_types=("loop_forest", "loop_depth_table", "il_module"),
    description="Discover natural loops, nesting forests, depths, and loop-simplify form for ILKERN CFGs.",
    metadata={
        "dependencies": [
            "domainlet.langsys.analyzer.cfg",
            "domainlet.langsys.ir.loop_nest",
            "domainlet.langsys.ir.loop_simplify",
        ]
    },
    executor=dispatched(
        {
            "discover_loops": _discover_loops,
            "build_loop_forest": _build_loop_forest,
            "compute_loop_depth": _compute_loop_depth,
            "simplify_loop_form": _simplify_loop_form,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
