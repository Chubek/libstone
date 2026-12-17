"""AMDGPU compute lowering: wavefronts, LDS/shared memory, waitcnt, and tensor ops."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amdgpu_compute',
    category='arch',
    stage='backend',
    operations=('lower_amdgpu', 'lower_tensor_ops', 'lower_memory_space', 'manage_wavefronts'),
    input_types=('compute_ir', 'amdgpu_mir'),
    output_types=('amdgpu_mir',),
    description='AMDGPU compute lowering: wavefronts, LDS/shared memory, waitcnt, and tensor ops.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_amdgpu(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_amdgpu: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_amdgpu: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_amdgpu: options must be a mapping")
    result = execute(kernel, 'lower_amdgpu', dict(payload), dict(options or ()))
    return result

def run_lower_tensor_ops(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_tensor_ops: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_tensor_ops: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_tensor_ops: options must be a mapping")
    result = execute(kernel, 'lower_tensor_ops', dict(payload), dict(options or ()))
    return result

def run_lower_memory_space(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_memory_space: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_memory_space: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_memory_space: options must be a mapping")
    result = execute(kernel, 'lower_memory_space', dict(payload), dict(options or ()))
    return result

def run_manage_wavefronts(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_wavefronts: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_wavefronts: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_wavefronts: options must be a mapping")
    result = execute(kernel, 'manage_wavefronts', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_amdgpu': run_lower_amdgpu,
    'lower_tensor_ops': run_lower_tensor_ops,
    'lower_memory_space': run_lower_memory_space,
    'manage_wavefronts': run_manage_wavefronts,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amdgpu_compute and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amdgpu_compute: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
