"""ILKERN profile kernel: LLVM-like typed module profile."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.ilkern._common import as_list, as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _apply_llvm_profile(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    module["profile"] = "llvm"
    module["typed"] = True
    module.setdefault("named_types", {})
    return {"module": module}


def _emit_typed_syntax(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    module = as_mapping(data)
    functions = as_list(module.get("functions", []))
    lines = [f"define {function.get('type', 'void')} @{function.get('name', 'fn')}()" for function in functions]
    return {"syntax": lines}


def _describe_llvm(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"profile": "llvm", "data": as_mapping(data)}


KERNEL = make_kernel(
    "ilkern.profiles.llvm_profile",
    category="profile",
    stage="specialization",
    operations=("apply_llvm_profile", "emit_typed_syntax", "describe_llvm"),
    input_types=("il_module", "type_table"),
    output_types=("llvm_module", "llvm_syntax"),
    description="Project ILKERN modules into an LLVM-like typed-function profile.",
    metadata={"dependencies": ["domainlet.fekern.semantic.type_check", "domainlet.langsys.analyzer.type_inference", "domainlet.bekern.layout.block_placement"]},
    executor=dispatched(
        {
            "apply_llvm_profile": _apply_llvm_profile,
            "emit_typed_syntax": _emit_typed_syntax,
            "describe_llvm": _describe_llvm,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
