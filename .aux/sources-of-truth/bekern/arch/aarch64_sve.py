"""AArch64 SVE (Scalable Vector Extension) lowering: predicate-guarded vector operations."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.aarch64_sve',
    category='arch',
    stage='backend',
    operations=('lower_sve', 'predicate_guarded', 'choose_vl',),
    input_types=('simd_ops', 'vector_width',),
    output_types=('machine_ir',),
    description='AArch64 SVE (Scalable Vector Extension) lowering: predicate-guarded vector operations.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_sve(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_sve: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_sve: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_sve: options must be a mapping")
    result = execute(kernel, 'lower_sve', dict(payload), dict(options or ()))
    return result

def run_predicate_guarded(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """predicate_guarded: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("predicate_guarded: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("predicate_guarded: options must be a mapping")
    result = execute(kernel, 'predicate_guarded', dict(payload), dict(options or ()))
    return result

def run_choose_vl(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """choose_vl: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("choose_vl: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("choose_vl: options must be a mapping")
    result = execute(kernel, 'choose_vl', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_sve': run_lower_sve,
    'predicate_guarded': run_predicate_guarded,
    'choose_vl': run_choose_vl,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.aarch64_sve and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.aarch64_sve: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
