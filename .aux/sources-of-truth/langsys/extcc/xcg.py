"""XCG — eXtensible Code Generator: emits target code from extension-aware IR.

Each extension contributes code-generation rules for the constructs it owns.
XCG coordinates emission through a dispatch table keyed by extension identity,
supporting multiple backends (C, LLVM IR, native) with extension-provided
lowering patterns. Modelled on Polyglot's code-generation delegation.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xcg",
    category="extcc",
    stage="backend",
    operations=(
        "register_emission_rule",
        "dispatch_extension_emit",
        "lower_to_target",
        "optimize_extension_code",
        "compose_emission_order",
        "emit_header_preamble",
        "emit_extension_runtime",
        "validate_target_constraints",
    ),
    input_types=("typed_ast", "extension_emission_rules", "target_spec"),
    output_types=("target_code", "emission_report", "runtime_library_refs"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.langsys.extcc.xsem",
            "downstream_consumer": None,
            "patchable_to_arch": True,
            "backend_targets": ["c", "llvm_ir", "mlir", "native"],
        },
        "references": {
            "polyglot_codegen": "Nystrom (2004) — Polyglot backend delegation",
            "xoc_backend": "Cox, Chang, Mohanram, Rixner (2008) — Xoc IR and codegen",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
