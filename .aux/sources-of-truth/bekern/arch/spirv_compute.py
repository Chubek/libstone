"""SPIR-V compute lowering: workgroup layout, subgroups, barriers, and descriptor sets."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.spirv_compute',
    category='arch',
    stage='backend',
    operations=('lower_spirv', 'lower_workgroup', 'lower_subgroup', 'manage_descriptor_sets'),
    input_types=('compute_ir', 'spirv_ir'),
    output_types=('spirv_module',),
    description='SPIR-V compute lowering: workgroup layout, subgroups, barriers, and descriptor sets.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_spirv(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_spirv: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_spirv: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_spirv: options must be a mapping")
    result = execute(kernel, 'lower_spirv', dict(payload), dict(options or ()))
    return result

def run_lower_workgroup(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_workgroup: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_workgroup: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_workgroup: options must be a mapping")
    result = execute(kernel, 'lower_workgroup', dict(payload), dict(options or ()))
    return result

def run_lower_subgroup(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_subgroup: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_subgroup: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_subgroup: options must be a mapping")
    result = execute(kernel, 'lower_subgroup', dict(payload), dict(options or ()))
    return result

def run_manage_descriptor_sets(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """manage_descriptor_sets: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("manage_descriptor_sets: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("manage_descriptor_sets: options must be a mapping")
    result = execute(kernel, 'manage_descriptor_sets', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_spirv': run_lower_spirv,
    'lower_workgroup': run_lower_workgroup,
    'lower_subgroup': run_lower_subgroup,
    'manage_descriptor_sets': run_manage_descriptor_sets,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.spirv_compute and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.spirv_compute: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
