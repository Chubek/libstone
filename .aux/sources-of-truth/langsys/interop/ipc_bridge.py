"""Lower calls and values to an IPC transport contract."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.interop.ipc_bridge", category="interop", stage="runtime",
    operations=("encode_request", "decode_request", "encode_response", "route_call"),
    input_types=("call", "transport_schema"), output_types=("ipc_message",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
