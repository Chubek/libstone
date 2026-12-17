"""Linear-scan register allocation: sort live intervals by start point, allocate on first-fit basis."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.linear_scan',
    category='regalloc',
    stage='backend',
    operations=('compute_live_intervals', 'scan_allocate', 'spill_active',),
    input_types=('live_ranges', 'regclass',),
    output_types=('allocation',),
    description='Linear-scan register allocation: sort live intervals by start point, allocate on first-fit basis.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_compute_live_intervals(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_live_intervals: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_live_intervals: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_live_intervals: options must be a mapping")
    result = execute(kernel, 'compute_live_intervals', dict(payload), dict(options or ()))
    return result

def run_scan_allocate(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """scan_allocate: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("scan_allocate: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("scan_allocate: options must be a mapping")
    result = execute(kernel, 'scan_allocate', dict(payload), dict(options or ()))
    return result

def run_spill_active(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """spill_active: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("spill_active: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("spill_active: options must be a mapping")
    result = execute(kernel, 'spill_active', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'compute_live_intervals': run_compute_live_intervals,
    'scan_allocate': run_scan_allocate,
    'spill_active': run_spill_active,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.linear_scan and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.linear_scan: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
