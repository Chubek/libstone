"""Marshal arguments and results across a foreign call boundary."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.call_marshalling", category="ffi", stage="lowering",
    operations=("pack_arguments", "unpack_results", "convert_scalars", "convert_aggregate"),
    input_types=("call", "abi_signature"), output_types=("marshalled_call",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
