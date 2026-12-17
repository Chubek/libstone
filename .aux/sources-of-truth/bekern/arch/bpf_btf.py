"""eBPF BTF/CO-RE: emit .BTF sections and resolve compile-once-run-everywhere relocations."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.bpf_btf',
    category='arch',
    stage='backend',
    operations=('lower_btf', 'emit_btf_sections', 'resolve_core_relocations'),
    input_types=('simd_ops', 'machine_ir'),
    output_types=('machine_ir',),
    description='eBPF BTF/CO-RE: emit .BTF sections and resolve compile-once-run-everywhere relocations.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_lower_btf(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """lower_btf: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("lower_btf: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("lower_btf: options must be a mapping")
    result = execute(kernel, 'lower_btf', dict(payload), dict(options or ()))
    return result

def run_emit_btf_sections(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """emit_btf_sections: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("emit_btf_sections: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("emit_btf_sections: options must be a mapping")
    result = execute(kernel, 'emit_btf_sections', dict(payload), dict(options or ()))
    return result

def run_resolve_core_relocations(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """resolve_core_relocations: apply architecture-specific encoding, ABI, or lowering rules."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("resolve_core_relocations: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("resolve_core_relocations: options must be a mapping")
    result = execute(kernel, 'resolve_core_relocations', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'lower_btf': run_lower_btf,
    'emit_btf_sections': run_emit_btf_sections,
    'resolve_core_relocations': run_resolve_core_relocations,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.bpf_btf and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.bpf_btf: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
