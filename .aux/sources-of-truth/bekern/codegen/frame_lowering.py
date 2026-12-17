"""Lower abstract frame objects to concrete stack offsets and spill/fill slots."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.codegen.frame_lowering',
    category='codegen',
    stage='backend',
    operations=('lower_frame', 'assign_stack_slots', 'compute_frame_size',),
    input_types=('machine_ir', 'calling_convention',),
    output_types=('machine_ir', 'frame_layout',),
    description='Lower abstract frame objects to concrete stack offsets and spill/fill slots.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_frame(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_frame: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_frame: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_frame: options must be a mapping")
    result = execute(kernel, 'lower_frame', dict(payload), dict(options or ()))
    return result

def run_assign_stack_slots(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """assign_stack_slots: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("assign_stack_slots: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("assign_stack_slots: options must be a mapping")
    result = execute(kernel, 'assign_stack_slots', dict(payload), dict(options or ()))
    return result

def run_compute_frame_size(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """compute_frame_size: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("compute_frame_size: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("compute_frame_size: options must be a mapping")
    result = execute(kernel, 'compute_frame_size', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_frame': run_lower_frame,
    'assign_stack_slots': run_assign_stack_slots,
    'compute_frame_size': run_compute_frame_size,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.codegen.frame_lowering and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.codegen.frame_lowering: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
