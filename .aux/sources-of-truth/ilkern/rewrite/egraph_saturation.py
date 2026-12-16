"""ILKERN rewrite kernel: equality saturation over IL expressions via fekern e-graphs."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Mapping

from domainlet.fekern.rewrite.egraph import (
    EGraph,
    ENodeOp,
    EqualitySaturation,
    PatNode,
    PatVar,
    SaturationConfig,
    StructuralRewrite,
)
from domainlet.fekern.rewrite.rewrite_scheduler import KERNEL as FEKERN_SCHEDULER
from domainlet.ilkern._common import (
    as_list,
    as_mapping,
    block_instructions,
    dispatched,
    ensure_module,
    module_functions,
)
from domainlet.ilkern._kernelkit import make_kernel


@dataclass(frozen=True)
class _ConstOp(ENodeOp):
    value: int

    @property
    def arity(self) -> int:
        return 0

    def op_cost(self) -> float:
        return 0.1

    def to_str(self) -> str:
        return str(self.value)


@dataclass(frozen=True)
class _VarOp(ENodeOp):
    name: str

    @property
    def arity(self) -> int:
        return 0

    def op_cost(self) -> float:
        return 0.1

    def to_str(self) -> str:
        return self.name


@dataclass(frozen=True)
class _BinaryOp(ENodeOp):
    symbol: str

    @property
    def arity(self) -> int:
        return 2

    def op_cost(self) -> float:
        return {"*": 5.0, "+": 1.0, "-": 1.0, "<<": 0.5}.get(self.symbol, 2.0)

    def to_str(self) -> str:
        return self.symbol


def _op_of(instruction: Mapping[str, Any]) -> str:
    return str(instruction.get("op", instruction.get("opcode", "nop")))


def _symbol_of(op: str) -> str | None:
    mapping = {"add": "+", "sub": "-", "mul": "*", "shl": "<<"}
    return mapping.get(op)


def _expression_roots(function: Mapping[str, Any]) -> dict[str, Any]:
    egraph = EGraph()
    value_ids: dict[str, Any] = {}
    roots: dict[str, Any] = {}
    for raw_block in as_list(function.get("blocks", [])):
        for instruction in block_instructions(as_mapping(raw_block)):
            op = _op_of(instruction)
            result = str(instruction.get("result", ""))
            symbol = _symbol_of(op)
            operands = as_list(instruction.get("operands", instruction.get("args", [])))
            node: Any
            if symbol is not None and len(operands) == 2:
                children = tuple(_operand_id(egraph, value_ids, item) for item in operands)
                node = egraph.add(_BinaryOp(symbol), children)
            elif op == "const":
                value = instruction.get("value", instruction.get("literal", 0))
                node = egraph.add(_ConstOp(int(value)) if isinstance(value, int) else _VarOp(str(value)))
            else:
                node = egraph.add(_VarOp(result or "anon"))
            if result:
                value_ids[result] = node
                roots[result] = node
    egraph.rebuild()
    return {"egraph": egraph, "roots": roots, "values": value_ids}


def _operand_id(egraph: EGraph, value_ids: Mapping[str, Any], item: Any) -> Any:
    if isinstance(item, bool):
        return egraph.add(_VarOp(str(item)))
    if isinstance(item, int):
        return egraph.add(_ConstOp(item))
    return value_ids.get(str(item), egraph.add(_VarOp(str(item))))


def _default_rules() -> list[Any]:
    add, mul, lsh = _BinaryOp("+"), _BinaryOp("*"), _BinaryOp("<<")
    return [
        StructuralRewrite("commute-add", PatNode(add, "?x", "?y"), PatNode(add, "?y", "?x")),
        StructuralRewrite("commute-mul", PatNode(mul, "?x", "?y"), PatNode(mul, "?y", "?x")),
        StructuralRewrite("add-zero", PatNode(add, "?x", PatNode(_ConstOp(0))), PatVar("?x")),
        StructuralRewrite("mul-one", PatNode(mul, "?x", PatNode(_ConstOp(1))), PatVar("?x")),
        StructuralRewrite(
            "mul-by-two",
            PatNode(mul, "?x", PatNode(_ConstOp(2))),
            PatNode(lsh, "?x", PatNode(_ConstOp(1))),
        ),
        StructuralRewrite(
            "add-same",
            PatNode(add, "?x", "?x"),
            PatNode(mul, "?x", PatNode(_ConstOp(2))),
        ),
    ]


def _rule_specs(payload: Mapping[str, Any]) -> list[str]:
    return [str(item) for item in as_list(payload.get("rules", []))]


def _build_egraph(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    graphs: dict[str, Any] = {}
    for function in module_functions(module):
        name = str(function.get("name", "anonymous"))
        built = _expression_roots(function)
        graphs[name] = {
            "classes": len(built["egraph"]),
            "nodes": built["egraph"].total_nodes(),
            "roots": sorted(built["roots"]),
        }
    fekern_result = FEKERN_SCHEDULER.run(
        {"data": {"functions": sorted(graphs)}}, operation="validate_input"
    )["result"]
    return {"egraphs": graphs, "fekern": fekern_result}


def _saturate(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    iter_limit = int(options.get("iter_limit", payload.get("iter_limit", 10)))
    reports: dict[str, Any] = {}
    for function in module_functions(module):
        name = str(function.get("name", "anonymous"))
        built = _expression_roots(function)
        rules = [rule for rule in _default_rules() if not _rule_specs(payload) or rule.name in _rule_specs(payload)]
        runner = EqualitySaturation(built["egraph"], rules)
        report = runner.run(SaturationConfig(iter_limit=iter_limit))
        reports[name] = {
            "iterations": report.iterations,
            "saturated": report.saturated,
            "total_nodes": report.total_nodes,
            "total_classes": report.total_classes,
            "applied_rules": {key: value for key, value in report.applied_rules_count.items()},
        }
    return {"saturation": reports}


def _extract_best(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    target = str(payload.get("root", ""))
    saturate_first = bool(payload.get("saturate", True))
    best: dict[str, Any] = {}
    for function in module_functions(module):
        name = str(function.get("name", "anonymous"))
        built = _expression_roots(function)
        if saturate_first:
            runner = EqualitySaturation(built["egraph"], _default_rules())
            runner.run(SaturationConfig(iter_limit=int(options.get("iter_limit", 10))))
        root = built["roots"].get(target)
        if root is None:
            roots = built["roots"]
            if not roots:
                continue
            root = next(reversed(roots.values()))
        extracted = built["egraph"].extract(root)
        best[name] = {
            "root": target or extracted.op.to_str(),
            "expression": _render_extraction(extracted),
            "cost": extracted.cost,
        }
    return {"extractions": best}


def _render_extraction(extracted: Any) -> Any:
    if not extracted.children:
        return extracted.op.to_str()
    return {
        "op": extracted.op.to_str(),
        "children": [_render_extraction(child) for child in extracted.children],
    }


KERNEL = make_kernel(
    "ilkern.rewrite.egraph_saturation",
    category="rewrite",
    stage="middle",
    operations=("build_egraph", "saturate", "extract_best"),
    input_types=("il_module", "expression_tree", "rewrite_rules"),
    output_types=("egraph_stats", "saturation_report", "extraction"),
    description="Run equality saturation over ILKERN expressions with fekern e-graphs and extract cheapest forms.",
    metadata={
        "dependencies": [
            "domainlet.fekern.rewrite.egraph",
            "domainlet.fekern.rewrite.rewrite_scheduler",
        ]
    },
    executor=dispatched(
        {
            "build_egraph": _build_egraph,
            "saturate": _saturate,
            "extract_best": _extract_best,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
