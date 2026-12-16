"""ILKERN aggregate kernel for interpreter and bytecode projections."""

from __future__ import annotations

from domainlet.ilkern._forward import forward_kernel


KERNEL = forward_kernel(
    "ilkern.interp",
    category="interp",
    stage="lowering",
    operations=(
        "encode_bytecode",
        "decode_bytecode",
        "verify_bytecode",
        "build_dispatch_table",
        "step_frame",
    ),
    input_types=("il_module", "bytecode", "frame"),
    output_types=("bytecode", "disassembly", "verification_report", "interp_state"),
    description="Aggregate bytecode encode/decode, verification, dispatch, and frame stepping.",
    routes={
        "encode_bytecode": ("domainlet.langsys.interp.bytecode_encoder", "assemble_unit"),
        "decode_bytecode": ("domainlet.langsys.interp.bytecode_decoder", "decode_stream"),
        "verify_bytecode": ("domainlet.langsys.interp.bytecode_verifier", "check_operand_bounds"),
        "build_dispatch_table": ("domainlet.langsys.interp.dispatch", "build_dispatch_table"),
        "step_frame": ("domainlet.langsys.interp.dispatch", "step_frame"),
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
