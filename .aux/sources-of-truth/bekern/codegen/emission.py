"""Emit assembly or binary encoding from machine IR with prologue/epilogue generation."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.codegen.emission',
    category='codegen',
    stage='backend',
    operations=('emit_instructions', 'emit_prologue', 'emit_epilogue', 'emit_data_sections',),
    input_types=('machine_ir', 'frame_info',),
    output_types=('assembly', 'object_code',),
    description='Emit assembly or binary encoding from machine IR with prologue/epilogue generation.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_emit_instructions(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_instructions: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_instructions: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_instructions: options must be a mapping")
    result = execute(kernel, 'emit_instructions', dict(payload), dict(options or ()))
    return result

def run_emit_prologue(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_prologue: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_prologue: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_prologue: options must be a mapping")
    result = execute(kernel, 'emit_prologue', dict(payload), dict(options or ()))
    return result

def run_emit_epilogue(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_epilogue: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_epilogue: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_epilogue: options must be a mapping")
    result = execute(kernel, 'emit_epilogue', dict(payload), dict(options or ()))
    return result

def run_emit_data_sections(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_data_sections: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_data_sections: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_data_sections: options must be a mapping")
    result = execute(kernel, 'emit_data_sections', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'emit_instructions': run_emit_instructions,
    'emit_prologue': run_emit_prologue,
    'emit_epilogue': run_emit_epilogue,
    'emit_data_sections': run_emit_data_sections,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.codegen.emission and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.codegen.emission: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
