"""Optimal DAG tiling via dynamic programming for instruction cover selection."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.isel.optimal_tiling',
    category='isel',
    stage='backend',
    operations=('tile_dag', 'compute_tile_cost', 'cover_optimally',),
    input_types=('ir_dag', 'tile_grammar', 'cost_model',),
    output_types=('tile_cover',),
    description='Optimal DAG tiling via dynamic programming for instruction cover selection.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_tile_dag(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """tile_dag: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("tile_dag: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("tile_dag: options must be a mapping")
    result = execute(kernel, 'tile_dag', dict(payload), dict(options or ()))
    return result

def run_compute_tile_cost(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_tile_cost: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_tile_cost: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_tile_cost: options must be a mapping")
    result = execute(kernel, 'compute_tile_cost', dict(payload), dict(options or ()))
    return result

def run_cover_optimally(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """cover_optimally: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("cover_optimally: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("cover_optimally: options must be a mapping")
    result = execute(kernel, 'cover_optimally', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'tile_dag': run_tile_dag,
    'compute_tile_cost': run_compute_tile_cost,
    'cover_optimally': run_cover_optimally,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.isel.optimal_tiling and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.isel.optimal_tiling: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
