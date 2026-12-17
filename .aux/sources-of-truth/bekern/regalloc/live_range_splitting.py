"""Split live ranges at call sites or loop boundaries to reduce spill pressure."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.live_range_splitting',
    category='regalloc',
    stage='backend',
    operations=('split_at_calls', 'split_at_loop_bounds', 'recompute_liveness',),
    input_types=('live_ranges', 'allocation', 'cfg',),
    output_types=('split_ranges', 'updated_allocation',),
    description='Split live ranges at call sites or loop boundaries to reduce spill pressure.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_split_at_calls(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """split_at_calls: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("split_at_calls: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("split_at_calls: options must be a mapping")
    result = execute(kernel, 'split_at_calls', dict(payload), dict(options or ()))
    return result

def run_split_at_loop_bounds(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """split_at_loop_bounds: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("split_at_loop_bounds: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("split_at_loop_bounds: options must be a mapping")
    result = execute(kernel, 'split_at_loop_bounds', dict(payload), dict(options or ()))
    return result

def run_recompute_liveness(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """recompute_liveness: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("recompute_liveness: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("recompute_liveness: options must be a mapping")
    result = execute(kernel, 'recompute_liveness', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'split_at_calls': run_split_at_calls,
    'split_at_loop_bounds': run_split_at_loop_bounds,
    'recompute_liveness': run_recompute_liveness,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.live_range_splitting and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.live_range_splitting: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
