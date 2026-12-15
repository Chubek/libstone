"""Adapt object layout, method lookup, and protocol dispatch across runtimes."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.object_protocol", category="interop", stage="middle",
    operations=("adapt_layout", "resolve_method", "box_object", "unbox_object"),
    input_types=("object_type", "protocol"), output_types=("interop_object",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
