"""Compute spill cost heuristics: weight by loop depth and use count to pick spill candidates."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.spill_cost',
    category='regalloc',
    stage='backend',
    operations=('compute_cost', 'rank_spill_candidates', 'estimate_savings',),
    input_types=('live_ranges', 'loop_info', 'cfg',),
    output_types=('spill_ranking',),
    description='Compute spill cost heuristics: weight by loop depth and use count to pick spill candidates.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_compute_cost(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_cost: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_cost: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_cost: options must be a mapping")
    result = execute(kernel, 'compute_cost', dict(payload), dict(options or ()))
    return result

def run_rank_spill_candidates(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """rank_spill_candidates: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("rank_spill_candidates: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("rank_spill_candidates: options must be a mapping")
    result = execute(kernel, 'rank_spill_candidates', dict(payload), dict(options or ()))
    return result

def run_estimate_savings(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """estimate_savings: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("estimate_savings: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("estimate_savings: options must be a mapping")
    result = execute(kernel, 'estimate_savings', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'compute_cost': run_compute_cost,
    'rank_spill_candidates': run_rank_spill_candidates,
    'estimate_savings': run_estimate_savings,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.spill_cost and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.spill_cost: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
