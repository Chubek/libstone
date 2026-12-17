"""ARM Thumb-2 encoding: mixed 16/32-bit instructions, IT blocks, and conditional execution packing."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.arm32_thumb2',
    category='arch',
    stage='backend',
    operations=('encode_t16', 'encode_t32', 'pack_it_blocks',),
    input_types=('arm_mir',),
    output_types=('binary',),
    description='ARM Thumb-2 encoding: mixed 16/32-bit instructions, IT blocks, and conditional execution packing.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_t16(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_t16: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_t16: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_t16: options must be a mapping")
    result = execute(kernel, 'encode_t16', dict(payload), dict(options or ()))
    return result

def run_encode_t32(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_t32: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_t32: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_t32: options must be a mapping")
    result = execute(kernel, 'encode_t32', dict(payload), dict(options or ()))
    return result

def run_pack_it_blocks(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """pack_it_blocks: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("pack_it_blocks: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("pack_it_blocks: options must be a mapping")
    result = execute(kernel, 'pack_it_blocks', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_t16': run_encode_t16,
    'encode_t32': run_encode_t32,
    'pack_it_blocks': run_pack_it_blocks,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.arm32_thumb2 and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.arm32_thumb2: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
