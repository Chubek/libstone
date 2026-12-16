"""ILKERN lowering kernel: machine-code emission bridge to bekern."""

from __future__ import annotations

from typing import Any, Mapping

from domainlet.bekern.codegen.assembler_emission import KERNEL as BEKERN_ASSEMBLER
from domainlet.bekern.codegen.binary_encoding import KERNEL as BEKERN_BINARY
from domainlet.ilkern._common import as_mapping, dispatched
from domainlet.ilkern._kernelkit import make_kernel


def _emit_assembly(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_ASSEMBLER.run({"data": data}, operation="print_asm")
    return {"assembly": result["result"]}


def _encode_binary(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    result = BEKERN_BINARY.run({"data": data}, operation="encode_instruction")
    return {"binary": result["result"]}


def _emit_object(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"object": as_mapping(data), "emitted": True}


def _describe_encoding(data: Any, _payload: Mapping[str, Any], _options: Mapping[str, Any]) -> Any:
    return {"data": as_mapping(data), "assembler": BEKERN_ASSEMBLER.advertisement, "binary": BEKERN_BINARY.advertisement}


KERNEL = make_kernel(
    "ilkern.lowering.codegen_bridge",
    category="lowering",
    stage="backend",
    operations=("emit_assembly", "encode_binary", "emit_object", "describe_encoding"),
    input_types=("machine_ir", "assembly"),
    output_types=("assembly", "binary", "object"),
    description="Emit assembly and binary from ILKERN machine IR via bekern codegen kernels.",
    metadata={"dependencies": ["domainlet.bekern.codegen.assembler_emission", "domainlet.bekern.codegen.binary_encoding", "domainlet.bekern.codegen.object_writer"]},
    executor=dispatched(
        {
            "emit_assembly": _emit_assembly,
            "encode_binary": _encode_binary,
            "emit_object": _emit_object,
            "describe_encoding": _describe_encoding,
        }
    ),
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
