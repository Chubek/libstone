"""NVPTX ABI: kernel parameter space, launch bounds, virtual registers, and returns."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.nvptx_abi',
    category='arch',
    stage='backend',
    operations=('assign_regs_nvptx', 'map_launch_bounds', 'compute_stack_args'),
    input_types=('nvptx_ir', 'kernel_args'),
    output_types=('ptx_param_layout',),
    description='NVPTX ABI: kernel parameter space, launch bounds, virtual registers, and returns.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_assign_regs_nvptx(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_regs_nvptx: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_regs_nvptx: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_regs_nvptx: options must be a mapping")
    result = execute(kernel, 'assign_regs_nvptx', dict(payload), dict(options or ()))
    return result

def run_map_launch_bounds(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """map_launch_bounds: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("map_launch_bounds: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("map_launch_bounds: options must be a mapping")
    result = execute(kernel, 'map_launch_bounds', dict(payload), dict(options or ()))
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
    'assign_regs_nvptx': run_assign_regs_nvptx,
    'map_launch_bounds': run_map_launch_bounds,
    'compute_stack_args': run_compute_stack_args,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.nvptx_abi and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.nvptx_abi: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
