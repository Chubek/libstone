"""SPARC V9 ABI: register-window management, %o0-%o5 argument assignment, and call lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.sparc64_abi',
    category='arch',
    stage='backend',
    operations=('assign_regs_sparc', 'manage_reg_windows', 'emit_call_seq',),
    input_types=('ir_call',),
    output_types=('lowered_call',),
    description='SPARC V9 ABI: register-window management, %o0-%o5 argument assignment, and call lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_assign_regs_sparc(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_regs_sparc: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_regs_sparc: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_regs_sparc: options must be a mapping")
    result = execute(kernel, 'assign_regs_sparc', dict(payload), dict(options or ()))
    return result

def run_manage_reg_windows(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_reg_windows: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_reg_windows: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_reg_windows: options must be a mapping")
    result = execute(kernel, 'manage_reg_windows', dict(payload), dict(options or ()))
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
    'assign_regs_sparc': run_assign_regs_sparc,
    'manage_reg_windows': run_manage_reg_windows,
    'emit_call_seq': run_emit_call_seq,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.sparc64_abi and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.sparc64_abi: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
