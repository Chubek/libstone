"""RISC-V Zc* compressed-extension lowering including Zcmp push/pop frames."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.riscv32_zc',
    category='arch',
    stage='backend',
    operations=('lower_zc', 'choose_compressed', 'manage_push_pop'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='RISC-V Zc* compressed-extension lowering including Zcmp push/pop frames.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_zc(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_zc: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_zc: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_zc: options must be a mapping")
    result = execute(kernel, 'lower_zc', dict(payload), dict(options or ()))
    return result

def run_choose_compressed(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """choose_compressed: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("choose_compressed: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("choose_compressed: options must be a mapping")
    result = execute(kernel, 'choose_compressed', dict(payload), dict(options or ()))
    return result

def run_manage_push_pop(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_push_pop: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_push_pop: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_push_pop: options must be a mapping")
    result = execute(kernel, 'manage_push_pop', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_zc': run_lower_zc,
    'choose_compressed': run_choose_compressed,
    'manage_push_pop': run_manage_push_pop,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.riscv32_zc and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.riscv32_zc: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
