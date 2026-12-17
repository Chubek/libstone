"""DirectX compute lowering: wave operations, resource handles, groupshared memory, and barriers."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.directx_compute',
    category='arch',
    stage='backend',
    operations=('lower_dxil', 'lower_wave_ops', 'lower_resource_ops', 'manage_resource_bindings'),
    input_types=('compute_ir', 'dxil_ir'),
    output_types=('dxil_module',),
    description='DirectX compute lowering: wave operations, resource handles, groupshared memory, and barriers.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_dxil(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_dxil: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_dxil: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_dxil: options must be a mapping")
    result = execute(kernel, 'lower_dxil', dict(payload), dict(options or ()))
    return result

def run_lower_wave_ops(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_wave_ops: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_wave_ops: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_wave_ops: options must be a mapping")
    result = execute(kernel, 'lower_wave_ops', dict(payload), dict(options or ()))
    return result

def run_lower_resource_ops(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_resource_ops: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_resource_ops: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_resource_ops: options must be a mapping")
    result = execute(kernel, 'lower_resource_ops', dict(payload), dict(options or ()))
    return result

def run_manage_resource_bindings(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_resource_bindings: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_resource_bindings: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_resource_bindings: options must be a mapping")
    result = execute(kernel, 'manage_resource_bindings', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_dxil': run_lower_dxil,
    'lower_wave_ops': run_lower_wave_ops,
    'lower_resource_ops': run_lower_resource_ops,
    'manage_resource_bindings': run_manage_resource_bindings,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.directx_compute and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.directx_compute: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
