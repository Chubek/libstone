"""Trampoline and thunk generation: closure entry points, virtual-method adjustment thunks, interface adapters, and tail-call stubs."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.generator.trampoline",
    category="generator",
    stage="middle",
    operations=('emit_closure_trampoline', 'emit_virtual_thunk', 'emit_interface_adapter', 'emit_tail_call'),
    input_types=('ir_lambda', 'vtable_layout', 'itable_layout'),
    output_types=('trampoline_ir',),
    description="Trampoline and thunk generation: closure entry points, virtual-method adjustment thunks, interface adapters, and tail-call stubs.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
