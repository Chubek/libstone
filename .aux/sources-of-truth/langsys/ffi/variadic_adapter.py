"""Adapt variadic calls using target va-list and promotion rules."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.variadic_adapter", category="ffi", stage="lowering",
    operations=("promote_arguments", "build_va_list", "read_va_arg", "validate_format"),
    input_types=("variadic_call", "target_abi"), output_types=("variadic_abi_call",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
