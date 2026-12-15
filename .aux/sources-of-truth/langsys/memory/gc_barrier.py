"""Insert write, read, and safepoint barriers required by a garbage collector."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.gc_barrier", category="memory", stage="lowering",
    operations=("identify_pointer_stores", "insert_write_barrier", "insert_read_barrier", "insert_safepoint"),
    input_types=("machine_ir", "gc_policy"), output_types=("barriered_ir",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
