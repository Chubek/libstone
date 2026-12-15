"""Resolve, validate, and materialize symbols supplied by a native library."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.native_symbol", category="ffi", stage="linking",
    operations=("lookup_symbol", "check_version", "apply_visibility", "bind_address"),
    input_types=("symbol_name", "library_manifest"), output_types=("native_binding",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
