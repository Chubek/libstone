"""Select allocation strategies and lower allocation/deallocation operations."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.allocator", category="memory", stage="lowering",
    operations=("select_allocator", "lower_allocate", "lower_deallocate", "size_class"),
    input_types=("allocation_ir", "target_runtime"), output_types=("allocation_plan",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
