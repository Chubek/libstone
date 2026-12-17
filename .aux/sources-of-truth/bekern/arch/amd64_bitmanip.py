"""AMD64 BMI1/BMI2 and ADX integer extension lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amd64_bitmanip',
    category='arch',
    stage='backend',
    operations=('lower_bmi', 'lower_bmi2', 'lower_adx'),
    input_types=('simd_ops', 'machine_ir', 'vector_width'),
    output_types=('machine_ir',),
    description='AMD64 BMI1/BMI2 and ADX integer extension lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_bmi(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_bmi: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_bmi: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_bmi: options must be a mapping")
    result = execute(kernel, 'lower_bmi', dict(payload), dict(options or ()))
    return result

def run_lower_bmi2(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_bmi2: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_bmi2: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_bmi2: options must be a mapping")
    result = execute(kernel, 'lower_bmi2', dict(payload), dict(options or ()))
    return result

def run_lower_adx(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_adx: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_adx: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_adx: options must be a mapping")
    result = execute(kernel, 'lower_adx', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_bmi': run_lower_bmi,
    'lower_bmi2': run_lower_bmi2,
    'lower_adx': run_lower_adx,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amd64_bitmanip and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amd64_bitmanip: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
