"""Build callback trampolines that re-enter the managed runtime safely."""
from domainlet.langsys._kernelkit import make_kernel
KERNEL = make_kernel("langsys.ffi.callback_bridge", category="ffi", stage="runtime",
    operations=("emit_trampoline", "enter_runtime", "marshal_callback", "leave_runtime"),
    input_types=("callback_signature", "runtime_context"), output_types=("callback_stub",),
    description=__doc__)
ADVERTISEMENT = KERNEL.advertisement
def get_advertisement(): return dict(ADVERTISEMENT)
