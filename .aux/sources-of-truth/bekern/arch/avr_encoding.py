"""AVR encoding: 16-bit opcode packing with 32-bit LDS/STS/JMP/CALL forms and indirect X/Y/Z modes."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.avr_encoding',
    category='arch',
    stage='backend',
    operations=('encode_avr16', 'encode_avr32', 'encode_indirect',),
    input_types=('avr_mir',),
    output_types=('binary',),
    description='AVR encoding: 16-bit opcode packing with 32-bit LDS/STS/JMP/CALL forms and indirect X/Y/Z modes.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_avr16(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_avr16: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_avr16: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_avr16: options must be a mapping")
    result = execute(kernel, 'encode_avr16', dict(payload), dict(options or ()))
    return result

def run_encode_avr32(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_avr32: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_avr32: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_avr32: options must be a mapping")
    result = execute(kernel, 'encode_avr32', dict(payload), dict(options or ()))
    return result

def run_encode_indirect(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_indirect: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_indirect: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_indirect: options must be a mapping")
    result = execute(kernel, 'encode_indirect', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_avr16': run_encode_avr16,
    'encode_avr32': run_encode_avr32,
    'encode_indirect': run_encode_indirect,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.avr_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.avr_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
