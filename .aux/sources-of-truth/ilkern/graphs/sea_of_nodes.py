"""ILKERN graph kernel: Sea-of-Nodes construction and scheduling."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.ir.def_use_graph import KERNEL as LANGSYS_DEF_USE


def _instruction_id(function_name: str, block_name: str, index: int, instruction: Mapping[str, Any]) -> str:
    explicit = instruction.get("id", instruction.get("result"))
    return str(explicit) if explicit else f"{function_name}.{block_name}.{index}"


def _build_graph(data: Any) -> dict[str, Any]:
    module = ensure_module(data)
    nodes: list[dict[str, Any]] = []
    edges: list[dict[str, str]] = []
    value_defs: dict[str, str] = {}
    previous_control: str | None = None
    previous_memory: str | None = None

    for raw_function in as_list(module.get("functions", [])):
        function = as_mapping(raw_function)
        function_name = str(function.get("name", "anonymous"))
        for raw_block in as_list(function.get("blocks", [])):
            block = as_mapping(raw_block)
            block_name = str(block.get("name", block.get("label", "entry")))
            control_id = f"ctrl.{function_name}.{block_name}"
            nodes.append(
                {
                    "id": control_id,
                    "kind": "control",
                    "op": "block",
                    "function": function_name,
                    "block": block_name,
                }
            )
            if previous_control is not None:
                edges.append({"from": previous_control, "to": control_id, "kind": "control"})
            previous_control = control_id

            for index, raw_instruction in enumerate(as_list(block.get("instructions", []))):
                instruction = as_mapping(raw_instruction)
                node_id = _instruction_id(function_name, block_name, index, instruction)
                opcode = str(instruction.get("op", instruction.get("opcode", "nop")))
                nodes.append(
                    {
                        "id": node_id,
                        "kind": "operation",
                        "op": opcode,
                        "function": function_name,
                        "block": block_name,
                        "ordinal": index,
                        "type": instruction.get("type", instruction.get("result_type", "unknown")),
                    }
                )
                edges.append({"from": control_id, "to": node_id, "kind": "control"})
                for operand in as_list(instruction.get("operands", instruction.get("args", []))):
                    producer = value_defs.get(str(operand))
                    if producer is not None:
                        edges.append({"from": producer, "to": node_id, "kind": "value", "value": str(operand)})
                if opcode in {"load", "store", "alloca", "call"}:
                    if previous_memory is not None:
                        edges.append({"from": previous_memory, "to": node_id, "kind": "memory"})
                    previous_memory = node_id
                result = instruction.get("result")
                if result:
                    value_defs[str(result)] = node_id

    def_use = LANGSYS_DEF_USE.run({"data": module}, operation="build_def_use")["result"]
    return {"nodes": nodes, "edges": edges, "values": value_defs, "langsys_def_use": def_use}


def _build_sea(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"sea_of_nodes": _build_graph(data)}


def _export_dag(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    graph = _build_graph(data)
    return {
        "nodes": [
            {"id": node["id"], "opcode": node["op"], "block": node.get("block", "entry")}
            for node in graph["nodes"]
            if node["kind"] == "operation"
        ],
        "edges": [edge for edge in graph["edges"] if edge["kind"] == "value"],
    }


def _schedule_nodes(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    graph = _build_graph(data)
    dependencies: dict[str, set[str]] = {str(node["id"]): set() for node in graph["nodes"]}
    for edge in graph["edges"]:
        if edge["kind"] in {"value", "memory"}:
            dependencies.setdefault(edge["to"], set()).add(edge["from"])
            dependencies.setdefault(edge["from"], set())
    ready = sorted(node for node, deps in dependencies.items() if not deps)
    order: list[str] = []
    while ready:
        current = ready.pop(0)
        order.append(current)
        for edge in graph["edges"]:
            if edge["from"] != current:
                continue
            target_deps = dependencies.get(edge["to"])
            if target_deps is None:
                continue
            target_deps.discard(current)
            if not target_deps and edge["to"] not in order and edge["to"] not in ready:
                ready.append(edge["to"])
        ready.sort()
    return {"order": order, "scheduled": len(order), "nodes": len(graph["nodes"])}


KERNEL = make_kernel(
    "ilkern.graphs.sea_of_nodes",
    category="graph",
    stage="middle",
    operations=("build_sea", "export_dag", "schedule_nodes"),
    input_types=("il_module", "ssa_module"),
    output_types=("sea_of_nodes", "ir_dag", "node_schedule"),
    description="Construct a Sea-of-Nodes graph with value, control, and memory edges.",
    metadata={
        "dependencies": [
            "domainlet.langsys.ir.def_use_graph",
            "domainlet.fekern.ast.visitor",
        ]
    },
    executor=dispatched(
        {
            "build_sea": _build_sea,
            "export_dag": _export_dag,
            "schedule_nodes": _schedule_nodes,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
