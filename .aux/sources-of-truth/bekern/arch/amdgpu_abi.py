"""AMDGPU HSA ABI: kernarg layout, SGPR preloads, VGPR work-item ids, and descriptors."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amdgpu_abi',
    category='arch',
    stage='backend',
    operations=('assign_regs_amdgpu', 'map_kernel_metadata', 'compute_stack_args'),
    input_types=('amdgpu_mir', 'kernel_args'),
    output_types=('amdgpu_calling_sequence',),
    description='AMDGPU HSA ABI: kernarg layout, SGPR preloads, VGPR work-item ids, and descriptors.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_assign_regs_amdgpu(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_regs_amdgpu: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_regs_amdgpu: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_regs_amdgpu: options must be a mapping")
    result = execute(kernel, 'assign_regs_amdgpu', dict(payload), dict(options or ()))
    return result

def run_map_kernel_metadata(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """map_kernel_metadata: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("map_kernel_metadata: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("map_kernel_metadata: options must be a mapping")
    result = execute(kernel, 'map_kernel_metadata', dict(payload), dict(options or ()))
    return result

def run_compute_stack_args(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_stack_args: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_stack_args: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_stack_args: options must be a mapping")
    result = execute(kernel, 'compute_stack_args', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'assign_regs_amdgpu': run_assign_regs_amdgpu,
    'map_kernel_metadata': run_map_kernel_metadata,
    'compute_stack_args': run_compute_stack_args,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amdgpu_abi and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amdgpu_abi: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
