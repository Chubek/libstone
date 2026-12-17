"""Machine-level copy propagation: forward copies and eliminate redundant register moves."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.peephole.copy_propagation',
    category='peephole',
    stage='backend',
    operations=('propagate_copies', 'eliminate_dead_copy', 'fold_in_place',),
    input_types=('machine_ir', 'def_use',),
    output_types=('machine_ir',),
    description='Machine-level copy propagation: forward copies and eliminate redundant register moves.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_propagate_copies(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """propagate_copies: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("propagate_copies: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("propagate_copies: options must be a mapping")
    result = execute(kernel, 'propagate_copies', dict(payload), dict(options or ()))
    return result

def run_eliminate_dead_copy(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """eliminate_dead_copy: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("eliminate_dead_copy: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("eliminate_dead_copy: options must be a mapping")
    result = execute(kernel, 'eliminate_dead_copy', dict(payload), dict(options or ()))
    return result

def run_fold_in_place(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """fold_in_place: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("fold_in_place: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("fold_in_place: options must be a mapping")
    result = execute(kernel, 'fold_in_place', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'propagate_copies': run_propagate_copies,
    'eliminate_dead_copy': run_eliminate_dead_copy,
    'fold_in_place': run_fold_in_place,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.peephole.copy_propagation and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.peephole.copy_propagation: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
