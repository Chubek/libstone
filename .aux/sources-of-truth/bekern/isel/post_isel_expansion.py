"""Expand pseudo-instructions and materialize large immediates after instruction selection."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.isel.post_isel_expansion',
    category='isel',
    stage='backend',
    operations=('expand_pseudo_inst', 'lower_const_pool', 'materialize_large_imm',),
    input_types=('machine_ir',),
    output_types=('machine_ir',),
    description='Expand pseudo-instructions and materialize large immediates after instruction selection.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_expand_pseudo_inst(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """expand_pseudo_inst: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("expand_pseudo_inst: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("expand_pseudo_inst: options must be a mapping")
    result = execute(kernel, 'expand_pseudo_inst', dict(payload), dict(options or ()))
    return result

def run_lower_const_pool(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_const_pool: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_const_pool: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_const_pool: options must be a mapping")
    result = execute(kernel, 'lower_const_pool', dict(payload), dict(options or ()))
    return result

def run_materialize_large_imm(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """materialize_large_imm: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("materialize_large_imm: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("materialize_large_imm: options must be a mapping")
    result = execute(kernel, 'materialize_large_imm', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'expand_pseudo_inst': run_expand_pseudo_inst,
    'lower_const_pool': run_lower_const_pool,
    'materialize_large_imm': run_materialize_large_imm,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.isel.post_isel_expansion and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.isel.post_isel_expansion: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
