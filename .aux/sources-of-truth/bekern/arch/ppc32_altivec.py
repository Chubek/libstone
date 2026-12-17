"""Power ISA 32 AltiVec/VMX 128-bit vector lowering with VSCR management."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.ppc32_altivec',
    category='arch',
    stage='backend',
    operations=('lower_altivec', 'lower_permute', 'manage_vscr'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='Power ISA 32 AltiVec/VMX 128-bit vector lowering with VSCR management.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_altivec(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_altivec: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_altivec: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_altivec: options must be a mapping")
    result = execute(kernel, 'lower_altivec', dict(payload), dict(options or ()))
    return result

def run_lower_permute(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_permute: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_permute: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_permute: options must be a mapping")
    result = execute(kernel, 'lower_permute', dict(payload), dict(options or ()))
    return result

def run_manage_vscr(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_vscr: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_vscr: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_vscr: options must be a mapping")
    result = execute(kernel, 'manage_vscr', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_altivec': run_lower_altivec,
    'lower_permute': run_lower_permute,
    'manage_vscr': run_manage_vscr,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.ppc32_altivec and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.ppc32_altivec: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
