"""Basic-block placement: reorder blocks to maximize fall-through and minimize taken branches."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.layout.block_placement',
    category='layout',
    stage='backend',
    operations=('chain_blocks', 'compute_fallthrough', 'reorder_basic_blocks',),
    input_types=('cfg', 'branch_probs',),
    output_types=('block_order',),
    description='Basic-block placement: reorder blocks to maximize fall-through and minimize taken branches.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_chain_blocks(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """chain_blocks: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("chain_blocks: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("chain_blocks: options must be a mapping")
    result = execute(kernel, 'chain_blocks', dict(payload), dict(options or ()))
    return result

def run_compute_fallthrough(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_fallthrough: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_fallthrough: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_fallthrough: options must be a mapping")
    result = execute(kernel, 'compute_fallthrough', dict(payload), dict(options or ()))
    return result

def run_reorder_basic_blocks(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """reorder_basic_blocks: order or partition basic blocks for locality."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("reorder_basic_blocks: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("reorder_basic_blocks: options must be a mapping")
    result = execute(kernel, 'reorder_basic_blocks', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'chain_blocks': run_chain_blocks,
    'compute_fallthrough': run_compute_fallthrough,
    'reorder_basic_blocks': run_reorder_basic_blocks,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.layout.block_placement and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.layout.block_placement: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
