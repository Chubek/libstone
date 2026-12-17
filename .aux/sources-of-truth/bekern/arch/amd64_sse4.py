"""AMD64 SSE4.1/SSE4.2 string and SIMD lowering including PCMPESTRI and CRC32."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amd64_sse4',
    category='arch',
    stage='backend',
    operations=('lower_sse4', 'lower_pclmul', 'lower_crc32', 'lower_popcnt'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='AMD64 SSE4.1/SSE4.2 string and SIMD lowering including PCMPESTRI and CRC32.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_sse4(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_sse4: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_sse4: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_sse4: options must be a mapping")
    result = execute(kernel, 'lower_sse4', dict(payload), dict(options or ()))
    return result

def run_lower_pclmul(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_pclmul: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_pclmul: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_pclmul: options must be a mapping")
    result = execute(kernel, 'lower_pclmul', dict(payload), dict(options or ()))
    return result

def run_lower_crc32(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_crc32: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_crc32: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_crc32: options must be a mapping")
    result = execute(kernel, 'lower_crc32', dict(payload), dict(options or ()))
    return result

def run_lower_popcnt(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_popcnt: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_popcnt: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_popcnt: options must be a mapping")
    result = execute(kernel, 'lower_popcnt', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_sse4': run_lower_sse4,
    'lower_pclmul': run_lower_pclmul,
    'lower_crc32': run_lower_crc32,
    'lower_popcnt': run_lower_popcnt,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amd64_sse4 and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amd64_sse4: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
