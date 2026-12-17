"""WebAssembly SIMD128 and relaxed-simd vector lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.wasm_simd128',
    category='arch',
    stage='backend',
    operations=('lower_simd128', 'lower_relaxed_simd', 'lower_v128_lanes'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='WebAssembly SIMD128 and relaxed-simd vector lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_simd128(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_simd128: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_simd128: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_simd128: options must be a mapping")
    result = execute(kernel, 'lower_simd128', dict(payload), dict(options or ()))
    return result

def run_lower_relaxed_simd(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_relaxed_simd: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_relaxed_simd: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_relaxed_simd: options must be a mapping")
    result = execute(kernel, 'lower_relaxed_simd', dict(payload), dict(options or ()))
    return result

def run_lower_v128_lanes(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_v128_lanes: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_v128_lanes: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_v128_lanes: options must be a mapping")
    result = execute(kernel, 'lower_v128_lanes', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_simd128': run_lower_simd128,
    'lower_relaxed_simd': run_lower_relaxed_simd,
    'lower_v128_lanes': run_lower_v128_lanes,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.wasm_simd128 and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.wasm_simd128: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
        )
    return handler(kernel, payload, options)


# ── CLI entry point ──


def _main(argv: Sequence[str] | None = None) -> int:
    """CLI: python -m domainlet.bekern.<category>.<module> [operation] [key=val ...]"""
    from domainlet.bekern._kernelkit import parse_kernel_argv
    args = list(argv or sys.argv[1:])
    operation = args.pop(0) if args and not args[0].startswith(('-', '@', '{', '[')) and '=' not in args[0] else KERNEL.operations[0]
    payload, options = parse_kernel_argv(args)
    options.setdefault('operation', operation)
    try:
        result = KERNEL.run(payload, **options)
    except (BackendInputError, KeyError, TypeError, ValueError) as exc:
        print(json.dumps({'status': 'error', 'message': str(exc)}), file=sys.stderr)
        return 1
    print(json.dumps(result, sort_keys=True, default=str))
    return 0


if __name__ == "__main__":
    sys.exit(_main())
