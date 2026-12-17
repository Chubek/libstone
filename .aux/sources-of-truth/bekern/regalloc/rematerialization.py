"""Rematerialize cheap constants instead of spilling to memory when register pressure is high."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.rematerialization',
    category='regalloc',
    stage='backend',
    operations=('find_remat_candidates', 'remat_instead_of_spill', 'insert_remat',),
    input_types=('live_ranges', 'instruction_set',),
    output_types=('allocation',),
    description='Rematerialize cheap constants instead of spilling to memory when register pressure is high.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_find_remat_candidates(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """find_remat_candidates: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("find_remat_candidates: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("find_remat_candidates: options must be a mapping")
    result = execute(kernel, 'find_remat_candidates', dict(payload), dict(options or ()))
    return result

def run_remat_instead_of_spill(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """remat_instead_of_spill: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("remat_instead_of_spill: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("remat_instead_of_spill: options must be a mapping")
    result = execute(kernel, 'remat_instead_of_spill', dict(payload), dict(options or ()))
    return result

def run_insert_remat(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """insert_remat: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("insert_remat: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("insert_remat: options must be a mapping")
    result = execute(kernel, 'insert_remat', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'find_remat_candidates': run_find_remat_candidates,
    'remat_instead_of_spill': run_remat_instead_of_spill,
    'insert_remat': run_insert_remat,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.rematerialization and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.rematerialization: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
