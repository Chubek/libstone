"""Graph-coloring register allocation: build interference graph, color it with K colors, spill if unsat."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.graph_coloring',
    category='regalloc',
    stage='backend',
    operations=('build_interference', 'color_graph', 'assign_registers',),
    input_types=('live_ranges', 'regclass',),
    output_types=('allocation',),
    description='Graph-coloring register allocation: build interference graph, color it with K colors, spill if unsat.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_build_interference(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """build_interference: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("build_interference: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("build_interference: options must be a mapping")
    result = execute(kernel, 'build_interference', dict(payload), dict(options or ()))
    return result

def run_color_graph(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """color_graph: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("color_graph: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("color_graph: options must be a mapping")
    result = execute(kernel, 'color_graph', dict(payload), dict(options or ()))
    return result

def run_assign_registers(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_registers: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_registers: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_registers: options must be a mapping")
    result = execute(kernel, 'assign_registers', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'build_interference': run_build_interference,
    'color_graph': run_color_graph,
    'assign_registers': run_assign_registers,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.graph_coloring and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.graph_coloring: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
