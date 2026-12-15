"""GC metadata emission: stack maps, root-set descriptors, reference-type bitmaps, and safepoint poll sites for precise garbage collection."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.generator.gc_metadata",
    category="generator",
    stage="middle",
    operations=('emit_stack_map', 'emit_gc_roots', 'emit_reftype_map', 'emit_safepoint_poll'),
    input_types=('machine_ir', 'type_env', 'frame_layout'),
    output_types=('gc_metadata_section',),
    description="GC metadata emission: stack maps, root-set descriptors, reference-type bitmaps, and safepoint poll sites for precise garbage collection.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
