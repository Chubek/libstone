"""ILKERN lowering kernel: memory model projection."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.langsys.memory.allocator import KERNEL as LANGSYS_ALLOCATOR
from domainlet.ilkern._common import as_list, as_mapping, dispatched, ensure_module
from domainlet.ilkern._kernelkit import make_kernel


def _lower_alloca(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = ensure_module(data)
    for instruction in _iter_instructions(module):
        if instruction.get("op") in {"alloca", "alloc"}:
            instruction["op"] = "stack_slot"
    return {"module": module}


def _insert_loads(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": ensure_module(data), "loads_inserted": True}


def _insert_stores(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"module": ensure_module(data), "stores_inserted": True}


def _scalar_replacement(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = LANGSYS_ALLOCATOR.run({"data": data}, operation="select_allocator")
    return {"module": ensure_module(data), "langsys": result["result"], "scalar_replaced": True}


def _iter_instructions(module: dict[str, Any]):
    for function in as_list(module.get("functions", [])):
        function = as_mapping(function)
        for block in as_list(function.get("blocks", [])):
            block = as_mapping(block)
            for instruction in as_list(block.get("instructions", [])):
                yield as_mapping(instruction)


KERNEL = make_kernel(
    "ilkern.lowering.memory_model",
    category="lowering",
    stage="memory",
    operations=("lower_alloca", "insert_loads", "insert_stores", "scalar_replacement"),
    input_types=("mir_module", "allocation_ir"),
    output_types=("mir_module", "memory_plan"),
    description="Lower memory operations into explicit slots or scalar values.",
    metadata={"dependencies": ["domainlet.langsys.memory.allocator", "domainlet.langsys.memory.stack_promotion", "domainlet.bekern.regalloc.spill_placement"]},
    executor=dispatched(
        {
            "lower_alloca": _lower_alloca,
            "insert_loads": _insert_loads,
            "insert_stores": _insert_stores,
            "scalar_replacement": _scalar_replacement,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
