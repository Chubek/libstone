"""Software pipelining via modulo scheduling: find minimal initiation interval and place operations."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.schedule.modulo_scheduling',
    category='schedule',
    stage='backend',
    operations=('compute_ii', 'modulo_place', 'unroll_kernel',),
    input_types=('loop_body', 'resource_model',),
    output_types=('pipelined_loop',),
    description='Software pipelining via modulo scheduling: find minimal initiation interval and place operations.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_compute_ii(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_ii: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_ii: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_ii: options must be a mapping")
    result = execute(kernel, 'compute_ii', dict(payload), dict(options or ()))
    return result

def run_modulo_place(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """modulo_place: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("modulo_place: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("modulo_place: options must be a mapping")
    result = execute(kernel, 'modulo_place', dict(payload), dict(options or ()))
    return result

def run_unroll_kernel(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """unroll_kernel: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("unroll_kernel: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("unroll_kernel: options must be a mapping")
    result = execute(kernel, 'unroll_kernel', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'compute_ii': run_compute_ii,
    'modulo_place': run_modulo_place,
    'unroll_kernel': run_unroll_kernel,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.schedule.modulo_scheduling and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.schedule.modulo_scheduling: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
