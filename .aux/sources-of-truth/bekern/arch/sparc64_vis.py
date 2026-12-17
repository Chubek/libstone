"""SPARC VIS/VIS2/VIS3 visual-instruction-set SIMD lowering."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.sparc64_vis',
    category='arch',
    stage='backend',
    operations=('lower_vis', 'lower_vis2', 'lower_vis3'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='SPARC VIS/VIS2/VIS3 visual-instruction-set SIMD lowering.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_vis(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vis: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vis: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vis: options must be a mapping")
    result = execute(kernel, 'lower_vis', dict(payload), dict(options or ()))
    return result

def run_lower_vis2(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vis2: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vis2: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vis2: options must be a mapping")
    result = execute(kernel, 'lower_vis2', dict(payload), dict(options or ()))
    return result

def run_lower_vis3(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_vis3: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_vis3: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_vis3: options must be a mapping")
    result = execute(kernel, 'lower_vis3', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_vis': run_lower_vis,
    'lower_vis2': run_lower_vis2,
    'lower_vis3': run_lower_vis3,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.sparc64_vis and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.sparc64_vis: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
