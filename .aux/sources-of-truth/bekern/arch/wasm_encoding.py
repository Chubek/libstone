"""WebAssembly binary encoding: LEB128 immediates, section layout, and structured-control opcodes."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.wasm_encoding',
    category='arch',
    stage='backend',
    operations=('encode_leb128', 'emit_sections', 'encode_control',),
    input_types=('wasm_mir',),
    output_types=('binary',),
    description='WebAssembly binary encoding: LEB128 immediates, section layout, and structured-control opcodes.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_leb128(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_leb128: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_leb128: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_leb128: options must be a mapping")
    result = execute(kernel, 'encode_leb128', dict(payload), dict(options or ()))
    return result

def run_emit_sections(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_sections: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_sections: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_sections: options must be a mapping")
    result = execute(kernel, 'emit_sections', dict(payload), dict(options or ()))
    return result

def run_encode_control(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_control: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_control: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_control: options must be a mapping")
    result = execute(kernel, 'encode_control', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_leb128': run_encode_leb128,
    'emit_sections': run_emit_sections,
    'encode_control': run_encode_control,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.wasm_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.wasm_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
