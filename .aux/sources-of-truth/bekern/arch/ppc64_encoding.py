"""PowerPC 64-bit encoding: fixed 32-bit instructions, CR fields, and AltiVec/VMX ops."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.ppc64_encoding',
    category='arch',
    stage='backend',
    operations=('encode_ppc32', 'pack_cr_fields', 'encode_altivec',),
    input_types=('ppc_mir',),
    output_types=('binary',),
    description='PowerPC 64-bit encoding: fixed 32-bit instructions, CR fields, and AltiVec/VMX ops.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_ppc32(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_ppc32: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_ppc32: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_ppc32: options must be a mapping")
    result = execute(kernel, 'encode_ppc32', dict(payload), dict(options or ()))
    return result

def run_pack_cr_fields(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """pack_cr_fields: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("pack_cr_fields: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("pack_cr_fields: options must be a mapping")
    result = execute(kernel, 'pack_cr_fields', dict(payload), dict(options or ()))
    return result

def run_encode_altivec(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_altivec: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_altivec: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_altivec: options must be a mapping")
    result = execute(kernel, 'encode_altivec', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'encode_ppc32': run_encode_ppc32,
    'pack_cr_fields': run_pack_cr_fields,
    'encode_altivec': run_encode_altivec,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.ppc64_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.ppc64_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
