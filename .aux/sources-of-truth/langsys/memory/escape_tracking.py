"""Track whether allocations and references escape their defining scope."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.escape_tracking", category="memory", stage="analysis",
    operations=("collect_uses", "propagate_escape", "classify_allocation", "summarize"),
    input_types=("cfg", "call_graph"), output_types=("escape_summary",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
