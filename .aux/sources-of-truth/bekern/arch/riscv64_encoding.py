"""RISC-V 64-bit encoding: RV64I base ISA, compressed (C) extension, and bitmanipulation (B) extension."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.riscv64_encoding',
    category='arch',
    stage='backend',
    operations=('encode_rv64i', 'encode_compressed', 'encode_bitmanip',),
    input_types=('riscv_mir',),
    output_types=('binary',),
    description='RISC-V 64-bit encoding: RV64I base ISA, compressed (C) extension, and bitmanipulation (B) extension.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_rv64i(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_rv64i: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_rv64i: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_rv64i: options must be a mapping")
    result = execute(kernel, 'encode_rv64i', dict(payload), dict(options or ()))
    return result

def run_encode_compressed(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_compressed: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_compressed: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_compressed: options must be a mapping")
    result = execute(kernel, 'encode_compressed', dict(payload), dict(options or ()))
    return result

def run_encode_bitmanip(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_bitmanip: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_bitmanip: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_bitmanip: options must be a mapping")
    result = execute(kernel, 'encode_bitmanip', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_rv64i': run_encode_rv64i,
    'encode_compressed': run_encode_compressed,
    'encode_bitmanip': run_encode_bitmanip,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.riscv64_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.riscv64_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
