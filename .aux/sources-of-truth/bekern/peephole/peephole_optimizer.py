"""Sliding-window peephole optimizer: apply local rewrite rules over a fixed-width instruction window."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.peephole.optimizer',
    category='peephole',
    stage='backend',
    operations=('apply_rules', 'slide_window', 'match_replace',),
    input_types=('machine_ir', 'rewrite_rules',),
    output_types=('machine_ir',),
    description='Sliding-window peephole optimizer: apply local rewrite rules over a fixed-width instruction window.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_apply_rules(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """apply_rules: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("apply_rules: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("apply_rules: options must be a mapping")
    result = execute(kernel, 'apply_rules', dict(payload), dict(options or ()))
    return result

def run_slide_window(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """slide_window: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("slide_window: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("slide_window: options must be a mapping")
    result = execute(kernel, 'slide_window', dict(payload), dict(options or ()))
    return result

def run_match_replace(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """match_replace: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("match_replace: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("match_replace: options must be a mapping")
    result = execute(kernel, 'match_replace', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'apply_rules': run_apply_rules,
    'slide_window': run_slide_window,
    'match_replace': run_match_replace,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.peephole.optimizer and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.peephole.optimizer: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
