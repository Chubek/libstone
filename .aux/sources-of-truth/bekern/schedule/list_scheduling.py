"""List scheduling: prioritize ready operations by critical-path length and issue them in order."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.schedule.list_scheduling',
    category='schedule',
    stage='backend',
    operations=('prioritize_ready_ops', 'schedule_dag', 'emit_schedule',),
    input_types=('dag', 'latency_model',),
    output_types=('schedule',),
    description='List scheduling: prioritize ready operations by critical-path length and issue them in order.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_prioritize_ready_ops(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """prioritize_ready_ops: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("prioritize_ready_ops: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("prioritize_ready_ops: options must be a mapping")
    result = execute(kernel, 'prioritize_ready_ops', dict(payload), dict(options or ()))
    return result

def run_schedule_dag(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """schedule_dag: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("schedule_dag: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("schedule_dag: options must be a mapping")
    result = execute(kernel, 'schedule_dag', dict(payload), dict(options or ()))
    return result

def run_emit_schedule(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_schedule: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_schedule: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_schedule: options must be a mapping")
    result = execute(kernel, 'emit_schedule', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'prioritize_ready_ops': run_prioritize_ready_ops,
    'schedule_dag': run_schedule_dag,
    'emit_schedule': run_emit_schedule,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.schedule.list_scheduling and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.schedule.list_scheduling: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
