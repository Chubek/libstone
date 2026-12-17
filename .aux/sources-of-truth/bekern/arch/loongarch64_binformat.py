"""loongarch64 binary format handling (ELF64 with PCALA pairs and SOP stack relocations): ELF/PE/COFF/Mach-O/wasm container selection, canonical section layout, and relocation encoding."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.loongarch64_binformat',
    category='arch',
    stage='backend',
    operations=('describe_format', 'plan_sections', 'encode_relocation', 'emit_object', 'map_sections', 'validate_object'),
    input_types=('machine_ir', 'sections', 'relocations'),
    output_types=('object_file',),
    description='loongarch64 binary format handling (ELF64 with PCALA pairs and SOP stack relocations): ELF/PE/COFF/Mach-O/wasm container selection, canonical section layout, and relocation encoding.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_describe_format(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """describe_format: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("describe_format: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("describe_format: options must be a mapping")
    result = execute(kernel, 'describe_format', dict(payload), dict(options or ()))
    return result

def run_plan_sections(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """plan_sections: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("plan_sections: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("plan_sections: options must be a mapping")
    result = execute(kernel, 'plan_sections', dict(payload), dict(options or ()))
    return result

def run_encode_relocation(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_relocation: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_relocation: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_relocation: options must be a mapping")
    result = execute(kernel, 'encode_relocation', dict(payload), dict(options or ()))
    return result

def run_emit_object(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_object: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_object: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_object: options must be a mapping")
    result = execute(kernel, 'emit_object', dict(payload), dict(options or ()))
    return result

def run_map_sections(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """map_sections: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("map_sections: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("map_sections: options must be a mapping")
    result = execute(kernel, 'map_sections', dict(payload), dict(options or ()))
    return result

def run_validate_object(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """validate_object: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("validate_object: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("validate_object: options must be a mapping")
    result = execute(kernel, 'validate_object', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'describe_format': run_describe_format,
    'plan_sections': run_plan_sections,
    'encode_relocation': run_encode_relocation,
    'emit_object': run_emit_object,
    'map_sections': run_map_sections,
    'validate_object': run_validate_object,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.loongarch64_binformat and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.loongarch64_binformat: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
