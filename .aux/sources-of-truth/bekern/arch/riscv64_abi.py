"""RISC-V psABI: register convention, argument/return assignment, and stack alignment."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.riscv64_abi',
    category='arch',
    stage='backend',
    operations=('assign_regs_rva', 'emit_call_rv', 'compute_stack_rv',),
    input_types=('ir_call',),
    output_types=('lowered_call',),
    description='RISC-V psABI: register convention, argument/return assignment, and stack alignment.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_assign_regs_rva(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_regs_rva: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_regs_rva: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_regs_rva: options must be a mapping")
    result = execute(kernel, 'assign_regs_rva', dict(payload), dict(options or ()))
    return result

def run_emit_call_rv(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_call_rv: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_call_rv: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_call_rv: options must be a mapping")
    result = execute(kernel, 'emit_call_rv', dict(payload), dict(options or ()))
    return result

def run_compute_stack_rv(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_stack_rv: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_stack_rv: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_stack_rv: options must be a mapping")
    result = execute(kernel, 'compute_stack_rv', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'assign_regs_rva': run_assign_regs_rva,
    'emit_call_rv': run_emit_call_rv,
    'compute_stack_rv': run_compute_stack_rv,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.riscv64_abi and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.riscv64_abi: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
