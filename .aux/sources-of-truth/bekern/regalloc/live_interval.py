"""Compute and manipulate live intervals (start/end points with use positions) for register allocators."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.live_interval',
    category='regalloc',
    stage='backend',
    operations=('compute_intervals', 'union_intervals', 'interval_overlap',),
    input_types=('liveness_info',),
    output_types=('live_intervals',),
    description='Compute and manipulate live intervals (start/end points with use positions) for register allocators.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_compute_intervals(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_intervals: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_intervals: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_intervals: options must be a mapping")
    result = execute(kernel, 'compute_intervals', dict(payload), dict(options or ()))
    return result

def run_union_intervals(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """union_intervals: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("union_intervals: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("union_intervals: options must be a mapping")
    result = execute(kernel, 'union_intervals', dict(payload), dict(options or ()))
    return result

def run_interval_overlap(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """interval_overlap: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("interval_overlap: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("interval_overlap: options must be a mapping")
    result = execute(kernel, 'interval_overlap', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'compute_intervals': run_compute_intervals,
    'union_intervals': run_union_intervals,
    'interval_overlap': run_interval_overlap,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.live_interval and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.live_interval: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
