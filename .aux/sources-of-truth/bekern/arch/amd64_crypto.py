"""AMD64 AES, PCLMULQDQ, and VAES cryptographic lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amd64_crypto',
    category='arch',
    stage='backend',
    operations=('lower_aes', 'lower_pclmul', 'lower_vaes'),
    input_types=('simd_ops', 'machine_ir', 'vector_width'),
    output_types=('machine_ir',),
    description='AMD64 AES, PCLMULQDQ, and VAES cryptographic lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_aes(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_aes: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_aes: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_aes: options must be a mapping")
    result = execute(kernel, 'lower_aes', dict(payload), dict(options or ()))
    return result

def run_lower_pclmul(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_pclmul: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_pclmul: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_pclmul: options must be a mapping")
    result = execute(kernel, 'lower_pclmul', dict(payload), dict(options or ()))
    return result

def run_lower_vaes(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vaes: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vaes: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vaes: options must be a mapping")
    result = execute(kernel, 'lower_vaes', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_aes': run_lower_aes,
    'lower_pclmul': run_lower_pclmul,
    'lower_vaes': run_lower_vaes,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amd64_crypto and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amd64_crypto: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
