"""Apply calling convention: assign argument/return registers, emit call sequences."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.codegen.calling_convention',
    category='codegen',
    stage='backend',
    operations=('assign_args', 'lower_call', 'lower_return',),
    input_types=('machine_ir', 'abi_descriptor',),
    output_types=('machine_ir',),
    description='Apply calling convention: assign argument/return registers, emit call sequences.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_assign_args(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_args: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_args: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_args: options must be a mapping")
    result = execute(kernel, 'assign_args', dict(payload), dict(options or ()))
    return result

def run_lower_call(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_call: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_call: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_call: options must be a mapping")
    result = execute(kernel, 'lower_call', dict(payload), dict(options or ()))
    return result

def run_lower_return(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_return: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_return: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_return: options must be a mapping")
    result = execute(kernel, 'lower_return', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'assign_args': run_assign_args,
    'lower_call': run_lower_call,
    'lower_return': run_lower_return,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.codegen.calling_convention and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.codegen.calling_convention: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
