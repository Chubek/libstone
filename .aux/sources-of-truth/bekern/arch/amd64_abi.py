"""System V AMD64 ABI: argument classification, register mapping, and stack layout."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amd64_abi',
    category='arch',
    stage='backend',
    operations=('classify_arg', 'lower_to_sysv', 'compute_stack_args',),
    input_types=('ir_call',),
    output_types=('lowered_call',),
    description='System V AMD64 ABI: argument classification, register mapping, and stack layout.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_classify_arg(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """classify_arg: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("classify_arg: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("classify_arg: options must be a mapping")
    result = execute(kernel, 'classify_arg', dict(payload), dict(options or ()))
    return result

def run_lower_to_sysv(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_to_sysv: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_to_sysv: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_to_sysv: options must be a mapping")
    result = execute(kernel, 'lower_to_sysv', dict(payload), dict(options or ()))
    return result

def run_compute_stack_args(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_stack_args: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_stack_args: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_stack_args: options must be a mapping")
    result = execute(kernel, 'compute_stack_args', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'classify_arg': run_classify_arg,
    'lower_to_sysv': run_lower_to_sysv,
    'compute_stack_args': run_compute_stack_args,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amd64_abi and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amd64_abi: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
