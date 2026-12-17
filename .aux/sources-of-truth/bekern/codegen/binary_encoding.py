"""Binary encoding: map assembly mnemonics to machine code words with relocation entries."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.codegen.binary_encoding',
    category='codegen',
    stage='backend',
    operations=('encode_instruction', 'encode_relocation', 'build_binary',),
    input_types=('assembly', 'encoding_tables',),
    output_types=('object_code', 'relocation_table',),
    description='Binary encoding: map assembly mnemonics to machine code words with relocation entries.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_instruction(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_instruction: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_instruction: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_instruction: options must be a mapping")
    result = execute(kernel, 'encode_instruction', dict(payload), dict(options or ()))
    return result

def run_encode_relocation(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_relocation: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_relocation: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_relocation: options must be a mapping")
    result = execute(kernel, 'encode_relocation', dict(payload), dict(options or ()))
    return result

def run_build_binary(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """build_binary: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("build_binary: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("build_binary: options must be a mapping")
    result = execute(kernel, 'build_binary', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_instruction': run_encode_instruction,
    'encode_relocation': run_encode_relocation,
    'build_binary': run_build_binary,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.codegen.binary_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.codegen.binary_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
