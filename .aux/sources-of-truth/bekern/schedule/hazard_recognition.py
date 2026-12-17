"""Detect pipeline hazards (data, structural, control) and insert stalls or reorder."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.schedule.hazard_recognition',
    category='schedule',
    stage='backend',
    operations=('detect_data_hazards', 'detect_structural_hazards', 'insert_stalls',),
    input_types=('schedule', 'pipeline_model',),
    output_types=('schedule', 'hazard_report',),
    description='Detect pipeline hazards (data, structural, control) and insert stalls or reorder.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_detect_data_hazards(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """detect_data_hazards: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("detect_data_hazards: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("detect_data_hazards: options must be a mapping")
    result = execute(kernel, 'detect_data_hazards', dict(payload), dict(options or ()))
    return result

def run_detect_structural_hazards(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """detect_structural_hazards: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("detect_structural_hazards: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("detect_structural_hazards: options must be a mapping")
    result = execute(kernel, 'detect_structural_hazards', dict(payload), dict(options or ()))
    return result

def run_insert_stalls(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """insert_stalls: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("insert_stalls: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("insert_stalls: options must be a mapping")
    result = execute(kernel, 'insert_stalls', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'detect_data_hazards': run_detect_data_hazards,
    'detect_structural_hazards': run_detect_structural_hazards,
    'insert_stalls': run_insert_stalls,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.schedule.hazard_recognition and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.schedule.hazard_recognition: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
