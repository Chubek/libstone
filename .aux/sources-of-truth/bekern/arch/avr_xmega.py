"""AVR XMEGA lowering: read-modify-write instructions, RAMPZ/EIND handling."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.avr_xmega',
    category='arch',
    stage='backend',
    operations=('lower_xmega', 'lower_rmw', 'manage_rampz'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='AVR XMEGA lowering: read-modify-write instructions, RAMPZ/EIND handling.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_xmega(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_xmega: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_xmega: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_xmega: options must be a mapping")
    result = execute(kernel, 'lower_xmega', dict(payload), dict(options or ()))
    return result

def run_lower_rmw(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_rmw: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_rmw: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_rmw: options must be a mapping")
    result = execute(kernel, 'lower_rmw', dict(payload), dict(options or ()))
    return result

def run_manage_rampz(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_rampz: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_rampz: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_rampz: options must be a mapping")
    result = execute(kernel, 'manage_rampz', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_xmega': run_lower_xmega,
    'lower_rmw': run_lower_rmw,
    'manage_rampz': run_manage_rampz,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.avr_xmega and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.avr_xmega: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
