"""RISC-V Vector Extension (RVV) lowering: configure vtype, set vl, and emit vector instructions."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.riscv64_rvv',
    category='arch',
    stage='backend',
    operations=('lower_rvv', 'configure_vtype', 'emit_vl',),
    input_types=('simd_ops', 'vector_width',),
    output_types=('machine_ir',),
    description='RISC-V Vector Extension (RVV) lowering: configure vtype, set vl, and emit vector instructions.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_rvv(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_rvv: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_rvv: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_rvv: options must be a mapping")
    result = execute(kernel, 'lower_rvv', dict(payload), dict(options or ()))
    return result

def run_configure_vtype(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """configure_vtype: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("configure_vtype: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("configure_vtype: options must be a mapping")
    result = execute(kernel, 'configure_vtype', dict(payload), dict(options or ()))
    return result

def run_emit_vl(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_vl: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_vl: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_vl: options must be a mapping")
    result = execute(kernel, 'emit_vl', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_rvv': run_lower_rvv,
    'configure_vtype': run_configure_vtype,
    'emit_vl': run_emit_vl,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.riscv64_rvv and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.riscv64_rvv: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
