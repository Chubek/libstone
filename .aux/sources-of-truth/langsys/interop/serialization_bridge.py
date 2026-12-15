"""Serialize values into a stable wire representation for another runtime."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.serialization_bridge", category="interop", stage="runtime",
    operations=("encode_value", "decode_value", "register_schema", "check_version"),
    input_types=("value", "schema"), output_types=("wire_value",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
