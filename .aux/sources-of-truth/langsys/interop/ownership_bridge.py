"""Transfer ownership and reference counts between managed runtimes."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.ownership_bridge", category="interop", stage="runtime",
    operations=("retain", "release", "transfer", "validate_lifetime"),
    input_types=("object_handle", "ownership_policy"), output_types=("foreign_handle",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
