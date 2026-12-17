"""Qualcomm Hexagon VLIW DSP encoding: 32-bit packets, duplex/compound sub-instructions, and HVX vector packing."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.hexagon_encoding',
    category='arch',
    stage='backend',
    operations=('encode_hexagon', 'encode_fixed32', 'encode_addr_modes',),
    input_types=('hexagon_mir',),
    output_types=('binary',),
    description='Qualcomm Hexagon VLIW DSP encoding: 32-bit packets, duplex/compound sub-instructions, and HVX vector packing.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_hexagon(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_hexagon: apply architecture-specific encoding rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_hexagon: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_hexagon: options must be a mapping")
    result = execute(kernel, 'encode_hexagon', dict(payload), dict(options or ()))
    return result

def run_encode_fixed32(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_fixed32: apply architecture-specific encoding rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_fixed32: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_fixed32: options must be a mapping")
    result = execute(kernel, 'encode_fixed32', dict(payload), dict(options or ()))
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
    'encode_hexagon': run_encode_hexagon,
    'encode_fixed32': run_encode_fixed32,
    'encode_addr_modes': run_encode_addr_modes,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.hexagon_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.hexagon_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
