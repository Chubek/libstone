"""Instrument memory operations for bounds, use-after-free, and race checks."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.memory.sanitizer", category="memory", stage="lowering",
    operations=("instrument_bounds", "instrument_lifetime", "instrument_race", "emit_runtime_hooks"),
    input_types=("machine_ir", "sanitizer_policy"), output_types=("instrumented_ir",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
