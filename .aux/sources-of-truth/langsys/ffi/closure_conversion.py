"""Convert closures into foreign-callable environments and entry points."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.closure_conversion", category="ffi", stage="lowering",
    operations=("capture_environment", "emit_entry", "adapt_receiver", "release_environment"),
    input_types=("lambda_ir", "capture_layout"), output_types=("closure_abi",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
