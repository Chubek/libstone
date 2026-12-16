"""ILKERN aggregate kernel for runtime, GC, RTTI, and unwinding services."""

from __future__ import annotations

from domainlet.ilkern._forward import forward_kernel


KERNEL = forward_kernel(
    "ilkern.runtime",
    category="runtime",
    stage="runtime",
    operations=(
        "resolve_virtual",
        "trace_heap",
        "walk_roots",
        "emit_typeinfo",
        "find_handler",
    ),
    input_types=("il_module", "runtime_state", "object_model"),
    output_types=("runtime_plan", "gc_report", "typeinfo", "unwind_result"),
    description="Aggregate dynamic dispatch, GC root/heap tracing, RTTI, and stack unwinding.",
    routes={
        "resolve_virtual": ("domainlet.langsys.runtime.dyn_dispatch", "resolve_virtual"),
        "trace_heap": ("domainlet.langsys.runtime.gc_support", "trace_heap"),
        "walk_roots": ("domainlet.langsys.runtime.gc_support", "walk_roots"),
        "emit_typeinfo": ("domainlet.langsys.runtime.rtti", "emit_typeinfo"),
        "find_handler": ("domainlet.langsys.runtime.stack_unwind", "find_handler"),
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
