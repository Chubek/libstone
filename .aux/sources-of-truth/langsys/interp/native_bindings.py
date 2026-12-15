"""Interp kernel: native bindings.

Native-function bindings and the host call bridge: signature
marshalling, host-call frames, and error propagation from native
callees back into the interpreter.
"""

from __future__ import annotations

from domainlet.langsys._kernelkit import make_kernel

KERNEL = make_kernel(
    "langsys.interp.native_bindings",
    category="interp",
    stage="runtime",
    operations=("register_native", "marshal_arguments", "invoke_native", "propagate_native_error"),
    input_types=("native_signature", "host_callable"),
    output_types=("native_binding",),
    description="Native-function bindings and the host call bridge: signature marshalling, host-call frames, and error propagation from native callees back into the interpreter.",
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
