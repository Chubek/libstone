"""Combine adjacent machine operations into fused/target-specific instructions after selection."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.isel.instruction_combine',
    category='isel',
    stage='backend',
    operations=('combine_ops', 'match_fused_op', 'simplify_sequence',),
    input_types=('machine_ir',),
    output_types=('machine_ir',),
    description='Combine adjacent machine operations into fused/target-specific instructions after selection.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_combine_ops(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """combine_ops: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("combine_ops: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("combine_ops: options must be a mapping")
    result = execute(kernel, 'combine_ops', dict(payload), dict(options or ()))
    return result

def run_match_fused_op(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """match_fused_op: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("match_fused_op: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("match_fused_op: options must be a mapping")
    result = execute(kernel, 'match_fused_op', dict(payload), dict(options or ()))
    return result

def run_simplify_sequence(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """simplify_sequence: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("simplify_sequence: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("simplify_sequence: options must be a mapping")
    result = execute(kernel, 'simplify_sequence', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'combine_ops': run_combine_ops,
    'match_fused_op': run_match_fused_op,
    'simplify_sequence': run_simplify_sequence,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.isel.instruction_combine and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.isel.instruction_combine: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
