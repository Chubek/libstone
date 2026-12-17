"""Fill branch delay slots with useful instructions from before or after the branch target."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.peephole.delay_slot_filling',
    category='peephole',
    stage='backend',
    operations=('find_fill_candidates', 'fill_delay_slot', 'annul_if_needed',),
    input_types=('machine_ir', 'delay_slot_model',),
    output_types=('machine_ir',),
    description='Fill branch delay slots with useful instructions from before or after the branch target.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_find_fill_candidates(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """find_fill_candidates: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("find_fill_candidates: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("find_fill_candidates: options must be a mapping")
    result = execute(kernel, 'find_fill_candidates', dict(payload), dict(options or ()))
    return result

def run_fill_delay_slot(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """fill_delay_slot: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("fill_delay_slot: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("fill_delay_slot: options must be a mapping")
    result = execute(kernel, 'fill_delay_slot', dict(payload), dict(options or ()))
    return result

def run_annul_if_needed(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """annul_if_needed: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("annul_if_needed: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("annul_if_needed: options must be a mapping")
    result = execute(kernel, 'annul_if_needed', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'find_fill_candidates': run_find_fill_candidates,
    'fill_delay_slot': run_fill_delay_slot,
    'annul_if_needed': run_annul_if_needed,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.peephole.delay_slot_filling and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.peephole.delay_slot_filling: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
