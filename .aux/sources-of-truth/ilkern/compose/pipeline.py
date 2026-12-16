"""ILKERN composition kernel: ordered execution of composable domainlets.

``pipeline`` is intentionally a *micro-program*, not a compiler driver.  It
accepts a JSON-shaped ``stages`` list, resolves each stage against an
advertised kernel (usually another ILKERN kernel, optionally one from
``fekern``, ``langsys``, or ``bekern``), and threads the result from one stage
into the next.  This makes ILKERN permutations explicit rather than hard-coding
a particular OOP/HIL/MIR/LIR/LLVM/MLIR/QBE pipeline.
"""

from __future__ import annotations

import importlib
from typing import Any, Mapping

from domainlet.bekern.codegen.calling_convention import KERNEL as BEKERN_CALLING_CONVENTION
from domainlet.fekern.ast.visitor import is_node, walk
from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel
from domainlet.langsys.analyzer.cfg import CFG


def _kernel_for(module_name: str) -> Any:
    if not module_name:
        raise ValueError("pipeline stage requires a non-empty module")
    module = importlib.import_module(module_name)
    if hasattr(module, "KERNEL"):
        return module.KERNEL
    if hasattr(module, "run"):
        return module
    raise ValueError(f"module {module_name!r} does not expose KERNEL or run()")


def _unwrap(result: Any) -> Any:
    if isinstance(result, Mapping):
        nested = result.get("result")
        if isinstance(nested, Mapping) and "value" in nested:
            return nested["value"]
    return result


def _compose(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    source = as_mapping(data)
    stages = as_list(source.get("stages", []))
    current: Any = source.get("data", source)
    trace: list[dict[str, Any]] = []

    for raw_stage in stages:
        if isinstance(raw_stage, str):
            stage = {"module": raw_stage}
        elif isinstance(raw_stage, Mapping):
            stage = as_mapping(raw_stage)
        else:
            stage = {"module": str(raw_stage)}

        module_name = str(stage.get("module", ""))
        operation = stage.get("operation")
        kernel = _kernel_for(module_name)

        if hasattr(kernel, "run"):
            options = stage.get("options", {})
            options = as_mapping(options) if isinstance(options, Mapping) else {}
            result = kernel.run(
                {"data": stage.get("data", current)},
                operation=operation,
                **{str(k): v for k, v in options.items()},
            )
        else:
            result = kernel(stage.get("data", current))

        current = _unwrap(result)
        trace.append(
            {
                "module": module_name,
                "operation": operation,
                "status": "ok",
            }
        )

    return {"data": current, "stages": trace, "composed": True}


def _run_pipeline(data: Any, payload: Mapping[str, Any], options: Mapping[str, Any]) -> Any:
    return _compose(data, payload, options)


def _describe_pipeline(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    source = as_mapping(data)
    stages = as_list(source.get("stages", []))
    return {
        "stages": [
            stage if isinstance(stage, Mapping) else {"module": stage}
            for stage in stages
        ],
        "backend_advertisement": BEKERN_CALLING_CONVENTION.advertisement,
        "cfg_class": CFG.__name__,
        "fekern_visitor_available": bool(is_node and walk),
    }


def _list_stages(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    source = as_mapping(data)
    return {"stages": [str(item) for item in as_list(source.get("stages", []))]}


KERNEL = make_kernel(
    "ilkern.compose.pipeline",
    category="compose",
    stage="coordination",
    operations=("compose", "run_pipeline", "describe_pipeline", "list_stages"),
    input_types=("il_module", "stage_list"),
    output_types=("il_module", "pipeline_trace"),
    description="Thread a JSON module through an ordered list of ILKERN-compatible domainlet kernels.",
    metadata={
        "dependencies": [
            "domainlet.fekern.ast.visitor",
            "domainlet.langsys.analyzer.cfg",
            "domainlet.bekern.codegen.calling_convention",
        ]
    },
    executor=dispatched(
        {
            "compose": _compose,
            "run_pipeline": _run_pipeline,
            "describe_pipeline": _describe_pipeline,
            "list_stages": _list_stages,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
