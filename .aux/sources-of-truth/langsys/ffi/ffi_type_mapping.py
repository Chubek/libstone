"""Map source-language types to C-compatible foreign types."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.ffi_type_mapping", category="ffi", stage="semantic",
    operations=("map_primitive", "map_pointer", "map_struct", "validate_compatibility"),
    input_types=("type_env", "foreign_type"), output_types=("ffi_type", "diagnostics"),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
