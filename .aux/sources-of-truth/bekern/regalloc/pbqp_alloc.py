"""PBQP (Partitioned Boolean Quadratic Programming) register allocation for optimal spill-aware assignment."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.regalloc.pbqp',
    category='regalloc',
    stage='backend',
    operations=('build_pbqp_matrix', 'solve_pbqp', 'extract_assignment',),
    input_types=('interference_graph', 'cost_vector',),
    output_types=('allocation',),
    description='PBQP (Partitioned Boolean Quadratic Programming) register allocation for optimal spill-aware assignment.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_build_pbqp_matrix(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """build_pbqp_matrix: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("build_pbqp_matrix: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("build_pbqp_matrix: options must be a mapping")
    result = execute(kernel, 'build_pbqp_matrix', dict(payload), dict(options or ()))
    return result

def run_solve_pbqp(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """solve_pbqp: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("solve_pbqp: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("solve_pbqp: options must be a mapping")
    result = execute(kernel, 'solve_pbqp', dict(payload), dict(options or ()))
    return result

def run_extract_assignment(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """extract_assignment: allocate physical registers to virtual registers or live ranges."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("extract_assignment: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("extract_assignment: options must be a mapping")
    result = execute(kernel, 'extract_assignment', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'build_pbqp_matrix': run_build_pbqp_matrix,
    'solve_pbqp': run_solve_pbqp,
    'extract_assignment': run_extract_assignment,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.regalloc.pbqp and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.regalloc.pbqp: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
