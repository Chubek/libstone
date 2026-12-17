"""Motorola 68000 (m68k/ColdFire) encoding: variable-length opcodes, effective-address extension words, and FPU ops."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.m68k_encoding',
    category='arch',
    stage='backend',
    operations=('encode_m68k', 'encode_fixed16', 'encode_addr_modes',),
    input_types=('m68k_mir',),
    output_types=('binary',),
    description='Motorola 68000 (m68k/ColdFire) encoding: variable-length opcodes, effective-address extension words, and FPU ops.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_m68k(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_m68k: apply architecture-specific encoding rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_m68k: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_m68k: options must be a mapping")
    result = execute(kernel, 'encode_m68k', dict(payload), dict(options or ()))
    return result

def run_encode_fixed16(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_fixed16: apply architecture-specific encoding rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_fixed16: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_fixed16: options must be a mapping")
    result = execute(kernel, 'encode_fixed16', dict(payload), dict(options or ()))
    return result

def run_encode_addr_modes(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_addr_modes: apply architecture-specific encoding rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_addr_modes: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_addr_modes: options must be a mapping")
    result = execute(kernel, 'encode_addr_modes', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_m68k': run_encode_m68k,
    'encode_fixed16': run_encode_fixed16,
    'encode_addr_modes': run_encode_addr_modes,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.m68k_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.m68k_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
