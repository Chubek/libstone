"""Compute value lifetimes and insert deterministic destruction points."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.lifetime", category="memory", stage="analysis",
    operations=("compute_liveness", "place_drops", "extend_lifetime", "check_use_after_free"),
    input_types=("ssa_ir", "ownership_facts"), output_types=("lifetime_map", "diagnostics"),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
