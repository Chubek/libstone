"""Validate affine borrows, moves, and mutable-aliasing constraints."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.borrow_checker", category="memory", stage="semantic",
    operations=("infer_borrows", "check_aliasing", "check_moves", "emit_diagnostics"),
    input_types=("typed_ir", "ownership_graph"), output_types=("borrow_facts", "diagnostics"),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
