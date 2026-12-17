"""VLIW bundle scheduling: pack independent operations into issue bundles respecting functional-unit constraints."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.schedule.bundle_scheduling',
    category='schedule',
    stage='backend',
    operations=('pack_bundles', 'check_bundle_constraints', 'emit_vliw',),
    input_types=('schedule', 'bundle_format',),
    output_types=('bundled_schedule',),
    description='VLIW bundle scheduling: pack independent operations into issue bundles respecting functional-unit constraints.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_pack_bundles(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """pack_bundles: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("pack_bundles: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("pack_bundles: options must be a mapping")
    result = execute(kernel, 'pack_bundles', dict(payload), dict(options or ()))
    return result

def run_check_bundle_constraints(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """check_bundle_constraints: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("check_bundle_constraints: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("check_bundle_constraints: options must be a mapping")
    result = execute(kernel, 'check_bundle_constraints', dict(payload), dict(options or ()))
    return result

def run_emit_vliw(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_vliw: reorder instructions subject to resource and dependency constraints."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_vliw: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_vliw: options must be a mapping")
    result = execute(kernel, 'emit_vliw', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'pack_bundles': run_pack_bundles,
    'check_bundle_constraints': run_check_bundle_constraints,
    'emit_vliw': run_emit_vliw,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.schedule.bundle_scheduling and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.schedule.bundle_scheduling: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
