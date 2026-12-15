"""Lower language-level signatures to a target ABI."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.abi_lowering", category="ffi", stage="lowering",
    operations=("classify_arguments", "assign_registers", "layout_stack", "lower_return"),
    input_types=("function_signature", "target_abi"), output_types=("abi_signature",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
