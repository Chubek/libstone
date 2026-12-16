"""ILKERN lowering kernel: bridge langsys semantic analysis into ILKERN."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.analyzer.type_inference import TypeInferenceEngine, get_advertisement as langsys_advertisement
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _infer_types(data: Any, payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    expr = payload.get("expr")
    if expr is not None and not isinstance(expr, Mapping):
        engine = TypeInferenceEngine()
        try:
            inferred = engine.infer(expr)
            return {"types": [str(inferred)], "advertisement": langsys_advertisement()}
        except Exception as exc:
            return {"types": [], "deferred": True, "reason": str(exc)}
    return {"types": [], "advertisement": langsys_advertisement()}


def _bind_symbols(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module.setdefault("symbol_table", {})
    module["symbol_table"].setdefault("bindings", [])
    return {"module": module}


def _lower_calls(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["lowered_calls"] = True
    return {"module": module}


def _emit_constraints(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module.setdefault("constraints", [])
    return {"module": module, "constraints": module["constraints"]}


KERNEL = make_kernel(
    "ilkern.lowering.semantic_bridge",
    category="lowering",
    stage="middle",
    operations=("infer_types", "bind_symbols", "lower_calls", "emit_constraints"),
    input_types=("ast", "expression", "symbol_table"),
    output_types=("type_set", "il_module", "constraints"),
    description="Expose langsys semantic analysis results to ILKERN combinators.",
    metadata={"dependencies": ["domainlet.langsys.analyzer.type_inference", "domainlet.fekern.semantic.symbol_binding"]},
    executor=dispatched(
        {
            "infer_types": _infer_types,
            "bind_symbols": _bind_symbols,
            "lower_calls": _lower_calls,
            "emit_constraints": _emit_constraints,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
