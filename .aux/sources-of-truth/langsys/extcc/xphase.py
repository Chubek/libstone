"""XPHASE — eXtensible Phase Scheduler: schedules compiler phases contributed by extensions.

Polyglot and Xoc compilers are organised as "phases" — coarse-grained compilation
steps that each extension contributes to. XPHASE schedules these phases respecting
inter-extension dependencies, phase ordering constraints, and optional parallelisation
of independent extension phases for faster compilation.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.extcc.xphase",
    category="extcc",
    stage="backend",
    operations=(
        "register_phase",
        "compute_phase_graph",
        "schedule_phases",
        "detect_phase_cycles",
        "parallelize_independent",
        "apply_extension_phases",
        "record_phase_timing",
        "report_phase_status",
    ),
    input_types=("phase_registry", "extension_manifest", "phase_constraints"),
    output_types=("phase_schedule", "execution_plan", "timing_report"),
    description=__doc__,
    metadata={
        "bridge": {
            "upstream_target": "domainlet.langsys.extcc.xweave",
            "downstream_consumer": "domainlet.langsys.extcc.xcg",
            "patchable_to_arch": False,
        },
        "references": {
            "xoc": "Cox, Chang, Mohanram, Rixner (2008) — Xoc: An Extension-Oriented Compiler",
            "polyglot_phases": "Nystrom, Clarkson, Myers (2003) — Polyglot compilation phases",
        },
    },
)

ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
