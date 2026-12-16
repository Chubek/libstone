"""ILKERN aggregate kernel for foreign-function boundaries."""

from __future__ import annotations

from domainlet.ilkern._forward import forward_kernel


KERNEL = forward_kernel(
    "ilkern.ffi",
    category="ffi",
    stage="lowering",
    operations=(
        "lower_abi",
        "marshal_call",
        "lookup_symbol",
        "adapt_variadic",
        "bridge_callback",
    ),
    input_types=("il_module", "abi_request", "foreign_symbol"),
    output_types=("abi_plan", "marshalled_call", "symbol_binding", "callback_bridge"),
    description="Aggregate ABI lowering, call marshalling, native symbols, variadics, and callbacks.",
    routes={
        "lower_abi": ("domainlet.langsys.ffi.abi_lowering", "classify_arguments"),
        "marshal_call": ("domainlet.langsys.ffi.call_marshalling", "pack_arguments"),
        "lookup_symbol": ("domainlet.langsys.ffi.native_symbol", "lookup_symbol"),
        "adapt_variadic": ("domainlet.langsys.ffi.variadic_adapter", "promote_arguments"),
        "bridge_callback": ("domainlet.langsys.ffi.callback_bridge", "emit_trampoline"),
    },
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    return dict(ADVERTISEMENT)
