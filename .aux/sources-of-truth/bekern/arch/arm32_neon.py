"""ARM32 NEON 128-bit SIMD and VFP floating-point extension lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.arm32_neon',
    category='arch',
    stage='backend',
    operations=('lower_neon', 'lower_fp16', 'lower_bfloat16', 'lower_vfp'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='ARM32 NEON 128-bit SIMD and VFP floating-point extension lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_neon(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_neon: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_neon: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_neon: options must be a mapping")
    result = execute(kernel, 'lower_neon', dict(payload), dict(options or ()))
    return result

def run_lower_fp16(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_fp16: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_fp16: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_fp16: options must be a mapping")
    result = execute(kernel, 'lower_fp16', dict(payload), dict(options or ()))
    return result

def run_lower_bfloat16(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_bfloat16: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_bfloat16: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_bfloat16: options must be a mapping")
    result = execute(kernel, 'lower_bfloat16', dict(payload), dict(options or ()))
    return result

def run_lower_vfp(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vfp: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vfp: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vfp: options must be a mapping")
    result = execute(kernel, 'lower_vfp', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_neon': run_lower_neon,
    'lower_fp16': run_lower_fp16,
    'lower_bfloat16': run_lower_bfloat16,
    'lower_vfp': run_lower_vfp,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.arm32_neon and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.arm32_neon: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
