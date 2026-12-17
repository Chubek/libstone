"""AArch64 SME/SME2 scalable matrix extension lowering with ZA storage and streaming-mode management."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.aarch64_sme',
    category='arch',
    stage='backend',
    operations=('lower_sme', 'lower_sme2', 'manage_streaming_mode', 'manage_za_storage'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='AArch64 SME/SME2 scalable matrix extension lowering with ZA storage and streaming-mode management.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_sme(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_sme: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_sme: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_sme: options must be a mapping")
    result = execute(kernel, 'lower_sme', dict(payload), dict(options or ()))
    return result

def run_lower_sme2(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_sme2: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_sme2: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_sme2: options must be a mapping")
    result = execute(kernel, 'lower_sme2', dict(payload), dict(options or ()))
    return result

def run_manage_streaming_mode(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_streaming_mode: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_streaming_mode: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_streaming_mode: options must be a mapping")
    result = execute(kernel, 'manage_streaming_mode', dict(payload), dict(options or ()))
    return result

def run_manage_za_storage(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_za_storage: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_za_storage: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_za_storage: options must be a mapping")
    result = execute(kernel, 'manage_za_storage', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_sme': run_lower_sme,
    'lower_sme2': run_lower_sme2,
    'manage_streaming_mode': run_manage_streaming_mode,
    'manage_za_storage': run_manage_za_storage,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.aarch64_sme and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.aarch64_sme: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
