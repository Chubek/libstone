"""RISC-V Zbb/Zbc/Zbs basic/carry-less/single-bit bitmanip lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.riscv64_zbb',
    category='arch',
    stage='backend',
    operations=('lower_zbb', 'lower_zbc', 'lower_zbs', 'lower_clz_ctz'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='RISC-V Zbb/Zbc/Zbs basic/carry-less/single-bit bitmanip lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_zbb(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_zbb: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_zbb: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_zbb: options must be a mapping")
    result = execute(kernel, 'lower_zbb', dict(payload), dict(options or ()))
    return result

def run_lower_zbc(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_zbc: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_zbc: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_zbc: options must be a mapping")
    result = execute(kernel, 'lower_zbc', dict(payload), dict(options or ()))
    return result

def run_lower_zbs(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_zbs: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_zbs: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_zbs: options must be a mapping")
    result = execute(kernel, 'lower_zbs', dict(payload), dict(options or ()))
    return result

def run_lower_clz_ctz(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_clz_ctz: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_clz_ctz: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_clz_ctz: options must be a mapping")
    result = execute(kernel, 'lower_clz_ctz', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_zbb': run_lower_zbb,
    'lower_zbc': run_lower_zbc,
    'lower_zbs': run_lower_zbs,
    'lower_clz_ctz': run_lower_clz_ctz,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.riscv64_zbb and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.riscv64_zbb: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
