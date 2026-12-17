"""Match IR DAG patterns to target machine instructions via pattern matching."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.isel.instruction_selection',
    category='isel',
    stage='post-isel',
    operations=('match_patterns', 'select_instructions', 'cover_dag',),
    input_types=('ir', 'target_description',),
    output_types=('machine_ir',),
    description='Match IR DAG patterns to target machine instructions via pattern matching.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_match_patterns(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """match_patterns: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("match_patterns: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("match_patterns: options must be a mapping")
    result = execute(kernel, 'match_patterns', dict(payload), dict(options or ()))
    return result

def run_select_instructions(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """select_instructions: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("select_instructions: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("select_instructions: options must be a mapping")
    result = execute(kernel, 'select_instructions', dict(payload), dict(options or ()))
    return result

def run_cover_dag(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """cover_dag: select target machine instructions for IR operations."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("cover_dag: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("cover_dag: options must be a mapping")
    result = execute(kernel, 'cover_dag', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'match_patterns': run_match_patterns,
    'select_instructions': run_select_instructions,
    'cover_dag': run_cover_dag,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.isel.instruction_selection and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.isel.instruction_selection: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
