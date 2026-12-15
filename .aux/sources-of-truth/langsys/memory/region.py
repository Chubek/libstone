"""Plan region allocation and bulk reclamation for scoped values."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.region", category="memory", stage="analysis",
    operations=("infer_regions", "assign_allocations", "insert_region_exit", "coalesce_regions"),
    input_types=("cfg", "allocation_sites"), output_types=("region_plan",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
