"""AVR ABI: 32 x 8-bit register file, X/Y/Z pointer pairs, and zero-reg call lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.avr_abi',
    category='arch',
    stage='backend',
    operations=('assign_regs_avr', 'manage_ptr_pairs', 'emit_call_seq',),
    input_types=('ir_call',),
    output_types=('lowered_call',),
    description='AVR ABI: 32 x 8-bit register file, X/Y/Z pointer pairs, and zero-reg call lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_assign_regs_avr(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_regs_avr: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_regs_avr: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_regs_avr: options must be a mapping")
    result = execute(kernel, 'assign_regs_avr', dict(payload), dict(options or ()))
    return result

def run_manage_ptr_pairs(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_ptr_pairs: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_ptr_pairs: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_ptr_pairs: options must be a mapping")
    result = execute(kernel, 'manage_ptr_pairs', dict(payload), dict(options or ()))
    return result

def run_emit_call_seq(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_call_seq: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_call_seq: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_call_seq: options must be a mapping")
    result = execute(kernel, 'emit_call_seq', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'assign_regs_avr': run_assign_regs_avr,
    'manage_ptr_pairs': run_manage_ptr_pairs,
    'emit_call_seq': run_emit_call_seq,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.avr_abi and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.avr_abi: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
