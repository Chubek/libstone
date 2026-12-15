"""Dynamic-dispatch runtime: virtual call resolution with polymorphic inline-cache (PIC) support for method lookups."""

from __future__ import annotations
from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.runtime.dyn_dispatch",
    category="runtime",
    stage="middle",
    operations=('resolve_virtual', 'cache_method', 'guard_polymorphic', 'emit_inline_cache'),
    input_types=('receiver_type', 'vtable', 'call_site'),
    output_types=('dispatch_trampoline',),
    description="Dynamic-dispatch runtime: virtual call resolution with polymorphic inline-cache (PIC) support for method lookups.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
