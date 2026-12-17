"""Split functions into hot and cold sections based on profile data for better I-cache utilization."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.layout.function_splitting',
    category='layout',
    stage='backend',
    operations=('hot_cold_split', 'mark_regions', 'emit_partitioned',),
    input_types=('cfg', 'profile_data',),
    output_types=('partitioned_cfg',),
    description='Split functions into hot and cold sections based on profile data for better I-cache utilization.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_hot_cold_split(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """hot_cold_split: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("hot_cold_split: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("hot_cold_split: options must be a mapping")
    result = execute(kernel, 'hot_cold_split', dict(payload), dict(options or ()))
    return result

def run_mark_regions(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """mark_regions: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("mark_regions: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("mark_regions: options must be a mapping")
    result = execute(kernel, 'mark_regions', dict(payload), dict(options or ()))
    return result

def run_emit_partitioned(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_partitioned: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_partitioned: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_partitioned: options must be a mapping")
    result = execute(kernel, 'emit_partitioned', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'hot_cold_split': run_hot_cold_split,
    'mark_regions': run_mark_regions,
    'emit_partitioned': run_emit_partitioned,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.layout.function_splitting and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.layout.function_splitting: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
