"""SPARC V9 encoding: fixed 32-bit formats, delayed control transfer, and VIS instruction packing."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.sparc64_encoding',
    category='arch',
    stage='backend',
    operations=('encode_sparc', 'emit_delayed_cti', 'encode_vis',),
    input_types=('sparc_mir',),
    output_types=('binary',),
    description='SPARC V9 encoding: fixed 32-bit formats, delayed control transfer, and VIS instruction packing.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_sparc(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_sparc: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_sparc: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_sparc: options must be a mapping")
    result = execute(kernel, 'encode_sparc', dict(payload), dict(options or ()))
    return result

def run_emit_delayed_cti(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_delayed_cti: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_delayed_cti: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_delayed_cti: options must be a mapping")
    result = execute(kernel, 'emit_delayed_cti', dict(payload), dict(options or ()))
    return result

def run_encode_vis(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_vis: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_vis: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_vis: options must be a mapping")
    result = execute(kernel, 'encode_vis', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_sparc': run_encode_sparc,
    'emit_delayed_cti': run_emit_delayed_cti,
    'encode_vis': run_encode_vis,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.sparc64_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.sparc64_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
