"""Tail duplication: clone small shared tails to improve block placement and enable further optimizations."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.layout.tail_duplication',
    category='layout',
    stage='backend',
    operations=('find_tails', 'duplicate_if_beneficial', 'merge_after_dup',),
    input_types=('cfg', 'size_budget',),
    output_types=('cfg',),
    description='Tail duplication: clone small shared tails to improve block placement and enable further optimizations.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_find_tails(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """find_tails: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("find_tails: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("find_tails: options must be a mapping")
    result = execute(kernel, 'find_tails', dict(payload), dict(options or ()))
    return result

def run_duplicate_if_beneficial(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """duplicate_if_beneficial: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("duplicate_if_beneficial: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("duplicate_if_beneficial: options must be a mapping")
    result = execute(kernel, 'duplicate_if_beneficial', dict(payload), dict(options or ()))
    return result

def run_merge_after_dup(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """merge_after_dup: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("merge_after_dup: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("merge_after_dup: options must be a mapping")
    result = execute(kernel, 'merge_after_dup', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'find_tails': run_find_tails,
    'duplicate_if_beneficial': run_duplicate_if_beneficial,
    'merge_after_dup': run_merge_after_dup,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.layout.tail_duplication and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.layout.tail_duplication: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
