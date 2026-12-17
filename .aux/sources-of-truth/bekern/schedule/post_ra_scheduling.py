"""Post-register-allocation scheduling: adjust schedule for spill code and anti-dependencies."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.schedule.post_ra_scheduling',
    category='schedule',
    stage='backend',
    operations=('reschedule_after_ra', 'fix_anti_deps', 'reorder_spills',),
    input_types=('schedule', 'allocation',),
    output_types=('final_schedule',),
    description='Post-register-allocation scheduling: adjust schedule for spill code and anti-dependencies.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_reschedule_after_ra(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """reschedule_after_ra: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("reschedule_after_ra: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("reschedule_after_ra: options must be a mapping")
    result = execute(kernel, 'reschedule_after_ra', dict(payload), dict(options or ()))
    return result

def run_fix_anti_deps(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """fix_anti_deps: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("fix_anti_deps: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("fix_anti_deps: options must be a mapping")
    result = execute(kernel, 'fix_anti_deps', dict(payload), dict(options or ()))
    return result

def run_reorder_spills(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """reorder_spills: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("reorder_spills: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("reorder_spills: options must be a mapping")
    result = execute(kernel, 'reorder_spills', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'reschedule_after_ra': run_reschedule_after_ra,
    'fix_anti_deps': run_fix_anti_deps,
    'reorder_spills': run_reorder_spills,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.schedule.post_ra_scheduling and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.schedule.post_ra_scheduling: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
