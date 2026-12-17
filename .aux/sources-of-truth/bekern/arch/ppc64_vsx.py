"""Power ISA 64 VSX vector-scalar extension lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.ppc64_vsx',
    category='arch',
    stage='backend',
    operations=('lower_vsx', 'lower_vsx_loads', 'manage_vsx_registers'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='Power ISA 64 VSX vector-scalar extension lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_vsx(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vsx: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vsx: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vsx: options must be a mapping")
    result = execute(kernel, 'lower_vsx', dict(payload), dict(options or ()))
    return result

def run_lower_vsx_loads(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vsx_loads: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vsx_loads: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vsx_loads: options must be a mapping")
    result = execute(kernel, 'lower_vsx_loads', dict(payload), dict(options or ()))
    return result

def run_manage_vsx_registers(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_vsx_registers: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_vsx_registers: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_vsx_registers: options must be a mapping")
    result = execute(kernel, 'manage_vsx_registers', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_vsx': run_lower_vsx,
    'lower_vsx_loads': run_lower_vsx_loads,
    'manage_vsx_registers': run_manage_vsx_registers,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.ppc64_vsx and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.ppc64_vsx: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
