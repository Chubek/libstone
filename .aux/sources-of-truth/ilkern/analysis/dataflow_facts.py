"""ILKERN analysis kernel: dataflow facts solved with the langsys framework."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    dispatched,
    ensure_block,
    ensure_instruction,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.analyzer.dataflow import (
    Block as DataflowBlock,
    CFG as DataflowCFG,
    DataflowProblem,
    Direction,
    FlatLattice,
    FlatValue,
    LivenessAnalysis,
    MapLattice,
    ReachingDefinitions,
    WorklistSolver,
    get_advertisement as langsys_dataflow_advertisement,
)

_FOLDABLE_OPS = {
    "add": lambda a, b: a + b,
    "sub": lambda a, b: a - b,
    "mul": lambda a, b: a * b,
}


def _operand_names(instruction: Mapping[str, Any]) -> list[str]:
    operands = instruction.get("operands", instruction.get("args", []))
    return [str(item) for item in as_list(operands)]


def _block_facts(block: Mapping[str, Any]) -> DataflowBlock:
    defined: set[str] = set()
    used: set[str] = set()
    for raw in as_list(block.get("instructions", [])):
        instruction = ensure_instruction(raw)
        for operand in _operand_names(instruction):
            if operand not in defined:
                used.add(operand)
        result = instruction.get("result")
        if result:
            defined.add(str(result))
    return DataflowBlock(defs=defined, uses=used)


def _dataflow_cfg(function: Mapping[str, Any]) -> DataflowCFG:
    cfg = DataflowCFG()
    entry = str(function.get("entry", "entry"))
    labels: list[str] = []
    for raw_block in as_list(function.get("blocks", [])):
        block = ensure_block(raw_block)
        label = str(block.get("name", f"bb{len(labels)}"))
        labels.append(label)
        cfg.add_node(label, data=_block_facts(block))
    successors_of: dict[str, list[str]] = {}
    for raw_block, label in zip(as_list(function.get("blocks", [])), labels):
        block = ensure_block(raw_block)
        successors = [
            str(item) for item in as_list(block.get("successors", [])) if str(item) in labels
        ]
        successors_of[label] = successors
        for successor in successors:
            cfg.add_edge(label, successor)
    if labels:
        cfg.set_entry(entry if entry in labels else labels[0])
        exits = [label for label in labels if not successors_of.get(label)]
        cfg.set_exit(exits[0] if exits else labels[-1])
    return cfg


class _IlkernConstantProblem(DataflowProblem[dict[str, FlatValue[int]]]):
    """Forward flat-constant propagation over ILKERN block instructions."""

    def __init__(self, variables: list[str]) -> None:
        self._variables = variables
        self._val_lat = FlatLattice[int]()
        self._lattice = MapLattice[str, FlatValue[int]](self._val_lat, domain=variables)

    @property
    def direction(self) -> Direction:
        return Direction.FORWARD

    @property
    def lattice(self) -> Any:
        return self._lattice

    def initial_boundary_value(self) -> dict[str, FlatValue[int]]:
        return {var: FlatValue.bot() for var in self._variables}

    def transfer(self, node: Any, in_val: dict[str, FlatValue[int]]) -> dict[str, FlatValue[int]]:
        out = dict(in_val)
        block = as_mapping(node.data) if node.data is not None else {}
        for raw in as_list(block.get("instructions", [])):
            instruction = ensure_instruction(raw)
            op = str(instruction.get("op", instruction.get("opcode", "nop")))
            result = instruction.get("result")
            if not result:
                continue
            name = str(result)
            if op == "const":
                value = instruction.get("value", instruction.get("literal"))
                out[name] = FlatValue.of(int(value)) if isinstance(value, int) else FlatValue.top()
                continue
            fold = _FOLDABLE_OPS.get(op)
            operands = _operand_names(instruction)
            if fold is not None and len(operands) == 2:
                left_val = _literal_of(out, instruction, 0, operands[0])
                right_val = _literal_of(out, instruction, 1, operands[1])
                if left_val is not None and right_val is not None:
                    out[name] = FlatValue.of(int(fold(left_val, right_val)))
                else:
                    out[name] = FlatValue.top()
                continue
            out[name] = FlatValue.top()
        return out


def _literal_of(
    in_val: Mapping[str, FlatValue[int]],
    instruction: Mapping[str, Any],
    position: int,
    fallback: str,
) -> int | None:
    operands = as_list(instruction.get("operands", instruction.get("args", [])))
    if position < len(operands) and isinstance(operands[position], int):
        return int(operands[position])
    state = in_val.get(fallback)
    if state is not None and state.is_concrete:
        return int(state.value)
    return None


def _solve_liveness(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    solver = WorklistSolver()
    report: dict[str, Any] = {}
    for function in module_functions(data):
        cfg = _dataflow_cfg(function)
        if not len(cfg):
            continue
        result = solver.solve(LivenessAnalysis(), cfg)
        report[str(function.get("name", "anonymous"))] = {
            label: {
                "live_in": sorted(result.live_in(label)),
                "live_out": sorted(result.live_out(label)),
            }
            for label in cfg.nodes()
        }
    return {"liveness": report, "langsys": langsys_dataflow_advertisement()}


def _solve_reaching_defs(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    solver = WorklistSolver()
    report: dict[str, Any] = {}
    for function in module_functions(data):
        cfg = _dataflow_cfg(function)
        if not len(cfg):
            continue
        result = solver.solve(ReachingDefinitions(), cfg)
        report[str(function.get("name", "anonymous"))] = {
            label: {
                "in": sorted(f"{definition.var}@{definition.site}" for definition in result.get_in(label)),
                "out": sorted(f"{definition.var}@{definition.site}" for definition in result.get_out(label)),
            }
            for label in cfg.nodes()
        }
    return {"reaching_definitions": report}


def _solve_constant_propagation(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    solver = WorklistSolver()
    report: dict[str, Any] = {}
    for function in module_functions(data):
        cfg = _dataflow_cfg(function)
        if not len(cfg):
            continue
        variables = sorted(
            {
                str(result)
                for block in as_list(function.get("blocks", []))
                for raw in as_list(as_mapping(block).get("instructions", []))
                if (result := ensure_instruction(raw).get("result"))
            }
        )
        result = solver.solve(_IlkernConstantProblem(variables), cfg)
        report[str(function.get("name", "anonymous"))] = {
            label: {
                name: _render_flat(state)
                for name, state in result.get_out(label).items()
            }
            for label in cfg.nodes()
        }
    return {"constant_states": report}


def _render_flat(state: FlatValue[int]) -> Any:
    if state.is_bottom:
        return "bottom"
    if state.is_top:
        return "top"
    return state.value


def _describe_dataflow(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    summary: dict[str, Any] = {}
    for function in module_functions(data):
        cfg = _dataflow_cfg(function)
        summary[str(function.get("name", "anonymous"))] = {
            "nodes": list(cfg.nodes()),
            "entry": cfg.entry,
            "exit": cfg.exit,
            "edges": [
                [label, successor]
                for label in cfg.nodes()
                for successor in cfg.successors(label)
            ],
        }
    return {"dataflow_graphs": summary, "langsys": langsys_dataflow_advertisement()}


KERNEL = make_kernel(
    "ilkern.analysis.dataflow_facts",
    category="analysis",
    stage="middle",
    operations=(
        "solve_liveness",
        "solve_reaching_defs",
        "solve_constant_propagation",
        "describe_dataflow",
    ),
    input_types=("il_module", "cfg"),
    output_types=("liveness_table", "reaching_defs_table", "constant_states"),
    description="Solve liveness, reaching definitions, and constant states with the langsys dataflow framework.",
    metadata={"dependencies": ["domainlet.langsys.analyzer.dataflow"]},
    executor=dispatched(
        {
            "solve_liveness": _solve_liveness,
            "solve_reaching_defs": _solve_reaching_defs,
            "solve_constant_propagation": _solve_constant_propagation,
            "describe_dataflow": _describe_dataflow,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
