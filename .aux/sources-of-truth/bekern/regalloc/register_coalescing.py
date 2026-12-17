"""Coalesce copy-connected live ranges when safe (Briggs/George conservative coalescing)."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.register_coalescing',
    category='regalloc',
    stage='backend',
    operations=('coalesce_copies', 'build_affinity_graph', 'conservative_merge',),
    input_types=('interference_graph', 'copy_set',),
    output_types=('coalesced_graph', 'copy_set',),
    description='Coalesce copy-connected live ranges when safe (Briggs/George conservative coalescing).',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_coalesce_copies(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """coalesce_copies: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("coalesce_copies: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("coalesce_copies: options must be a mapping")
    result = execute(kernel, 'coalesce_copies', dict(payload), dict(options or ()))
    return result

def run_build_affinity_graph(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """build_affinity_graph: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("build_affinity_graph: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("build_affinity_graph: options must be a mapping")
    result = execute(kernel, 'build_affinity_graph', dict(payload), dict(options or ()))
    return result

def run_conservative_merge(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """conservative_merge: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("conservative_merge: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("conservative_merge: options must be a mapping")
    result = execute(kernel, 'conservative_merge', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'coalesce_copies': run_coalesce_copies,
    'build_affinity_graph': run_build_affinity_graph,
    'conservative_merge': run_conservative_merge,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.register_coalescing and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.register_coalescing: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
