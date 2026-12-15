"""Negotiate ABI, schema, and feature versions between components."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.version_handshake", category="interop", stage="linking",
    operations=("advertise_features", "negotiate_version", "check_compatibility", "report_mismatch"),
    input_types=("local_manifest", "peer_manifest"), output_types=("handshake_result",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
