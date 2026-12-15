"""XWEAVE — eXtensible Weaving System: composes multiple extensions into a coherent pipeline.

Modelled on Xoc's weaving mechanism where compilation passes contributed by
different extensions are woven into an execution order respecting dependencies,
data-flow, and scheduling constraints. Handles the "extension composition
problem" — ensuring passes from N extensions compose without conflict.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xweave",
    category="extcc",
    stage="middle",
    operations=(
        "register_pass",
        "resolve_pass_order",
        "weave_extension_passes",
        "detect_pass_conflicts",
        "inline_pass_sequences",
        "validate_pass_graph",
        "schedule_weave",
        "rewind_on_extension_change",
    ),
    input_types=("pass_registry", "extension_manifest", "pass_dependencies"),
    output_types=("pass_schedule", "weave_graph", "conflict_report"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.langsys.extcc.xext",
            "downstream_consumer": "domainlet.langsys.extcc.xphase",
            "patchable_to_arch": False,
        },
        "references": {
            "xoc": "Cox, Chang, Mohanram, Rixner (2008) — Xoc: An Extension-Oriented Compiler",
            "pass_composition": "Lerner, Grove, Chambers (2002) — Composing dataflow analyses",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
