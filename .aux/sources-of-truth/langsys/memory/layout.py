"""Compute object, field, array, and vtable layouts under an ABI."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.layout", category="memory", stage="semantic",
    operations=("layout_struct", "layout_union", "layout_array", "layout_object"),
    input_types=("type_graph", "target_abi"), output_types=("layout_map",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
