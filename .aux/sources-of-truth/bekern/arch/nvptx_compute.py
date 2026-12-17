"""NVPTX compute lowering: thread blocks, warp/lane operations, shared memory, and barriers."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.nvptx_compute',
    category='arch',
    stage='backend',
    operations=('lower_nvptx', 'lower_lane_ops', 'lower_global_memory', 'manage_thread_blocks'),
    input_types=('compute_ir', 'nvptx_mir'),
    output_types=('nvptx_mir',),
    description='NVPTX compute lowering: thread blocks, warp/lane operations, shared memory, and barriers.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_nvptx(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_nvptx: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_nvptx: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_nvptx: options must be a mapping")
    result = execute(kernel, 'lower_nvptx', dict(payload), dict(options or ()))
    return result

def run_lower_lane_ops(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_lane_ops: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_lane_ops: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_lane_ops: options must be a mapping")
    result = execute(kernel, 'lower_lane_ops', dict(payload), dict(options or ()))
    return result

def run_lower_global_memory(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_global_memory: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_global_memory: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_global_memory: options must be a mapping")
    result = execute(kernel, 'lower_global_memory', dict(payload), dict(options or ()))
    return result

def run_manage_thread_blocks(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_thread_blocks: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_thread_blocks: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_thread_blocks: options must be a mapping")
    result = execute(kernel, 'manage_thread_blocks', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_nvptx': run_lower_nvptx,
    'lower_lane_ops': run_lower_lane_ops,
    'lower_global_memory': run_lower_global_memory,
    'manage_thread_blocks': run_manage_thread_blocks,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.nvptx_compute and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.nvptx_compute: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
