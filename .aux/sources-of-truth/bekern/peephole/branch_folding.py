"""Branch folding and jump threading at the machine level: redirect chains and eliminate dead blocks."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.peephole.branch_folding',
    category='peephole',
    stage='backend',
    operations=('fold_branch', 'redirect_jump', 'eliminate_unreachable',),
    input_types=('machine_ir', 'cfg',),
    output_types=('machine_ir', 'updated_cfg',),
    description='Branch folding and jump threading at the machine level: redirect chains and eliminate dead blocks.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_fold_branch(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """fold_branch: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("fold_branch: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("fold_branch: options must be a mapping")
    result = execute(kernel, 'fold_branch', dict(payload), dict(options or ()))
    return result

def run_redirect_jump(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """redirect_jump: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("redirect_jump: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("redirect_jump: options must be a mapping")
    result = execute(kernel, 'redirect_jump', dict(payload), dict(options or ()))
    return result

def run_eliminate_unreachable(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """eliminate_unreachable: apply local rewrite rules within a sliding window."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("eliminate_unreachable: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("eliminate_unreachable: options must be a mapping")
    result = execute(kernel, 'eliminate_unreachable', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'fold_branch': run_fold_branch,
    'redirect_jump': run_redirect_jump,
    'eliminate_unreachable': run_eliminate_unreachable,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.peephole.branch_folding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.peephole.branch_folding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
