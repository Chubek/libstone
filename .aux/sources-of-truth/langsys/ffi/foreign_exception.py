"""Translate exceptions and error codes at a foreign-language boundary."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.foreign_exception", category="ffi", stage="runtime",
    operations=("encode_exception", "decode_error", "install_personality", "build_landing_pad"),
    input_types=("exception", "foreign_abi"), output_types=("boundary_error",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
