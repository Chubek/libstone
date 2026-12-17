"""RISC-V Zba address-generation bitmanip lowering (SH1ADD/SH2ADD/SH3ADD)."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.riscv64_zba',
    category='arch',
    stage='backend',
    operations=('lower_zba', 'lower_address_generation', 'materialize_large_imm'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='RISC-V Zba address-generation bitmanip lowering (SH1ADD/SH2ADD/SH3ADD).',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_zba(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_zba: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_zba: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_zba: options must be a mapping")
    result = execute(kernel, 'lower_zba', dict(payload), dict(options or ()))
    return result

def run_lower_address_generation(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_address_generation: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_address_generation: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_address_generation: options must be a mapping")
    result = execute(kernel, 'lower_address_generation', dict(payload), dict(options or ()))
    return result

def run_materialize_large_imm(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """materialize_large_imm: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("materialize_large_imm: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("materialize_large_imm: options must be a mapping")
    result = execute(kernel, 'materialize_large_imm', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_zba': run_lower_zba,
    'lower_address_generation': run_lower_address_generation,
    'materialize_large_imm': run_materialize_large_imm,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.riscv64_zba and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.riscv64_zba: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
