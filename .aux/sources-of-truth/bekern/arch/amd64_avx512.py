"""AMD64 AVX-512 EVEX vector and mask lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amd64_avx512',
    category='arch',
    stage='backend',
    operations=('lower_avx512', 'lower_masked', 'lower_broadcast', 'lower_compress'),
    input_types=('simd_ops', 'machine_ir', 'vector_width'),
    output_types=('machine_ir',),
    description='AMD64 AVX-512 EVEX vector and mask lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_avx512(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_avx512: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_avx512: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_avx512: options must be a mapping")
    result = execute(kernel, 'lower_avx512', dict(payload), dict(options or ()))
    return result

def run_lower_masked(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_masked: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_masked: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_masked: options must be a mapping")
    result = execute(kernel, 'lower_masked', dict(payload), dict(options or ()))
    return result

def run_lower_broadcast(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_broadcast: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_broadcast: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_broadcast: options must be a mapping")
    result = execute(kernel, 'lower_broadcast', dict(payload), dict(options or ()))
    return result

def run_lower_compress(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_compress: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_compress: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_compress: options must be a mapping")
    result = execute(kernel, 'lower_compress', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_avx512': run_lower_avx512,
    'lower_masked': run_lower_masked,
    'lower_broadcast': run_lower_broadcast,
    'lower_compress': run_lower_compress,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amd64_avx512 and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amd64_avx512: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
