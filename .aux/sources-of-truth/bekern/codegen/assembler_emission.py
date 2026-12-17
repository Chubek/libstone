"""Pretty-print machine IR as assembly text with assembler directives and labels."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.codegen.assembler_emission',
    category='codegen',
    stage='backend',
    operations=('print_asm', 'print_directives', 'print_symbol_table',),
    input_types=('machine_ir', 'assembler_dialect',),
    output_types=('assembly_text',),
    description='Pretty-print machine IR as assembly text with assembler directives and labels.',
)
ADVERTISEMENT = KERNEL.advertisement


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_print_asm(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """print_asm: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("print_asm: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("print_asm: options must be a mapping")
    result = execute(kernel, 'print_asm', dict(payload), dict(options or ()))
    return result

def run_print_directives(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """print_directives: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("print_directives: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("print_directives: options must be a mapping")
    result = execute(kernel, 'print_directives', dict(payload), dict(options or ()))
    return result

def run_print_symbol_table(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """print_symbol_table: emit or lower machine IR to assembly or binary encoding."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("print_symbol_table: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("print_symbol_table: options must be a mapping")
    result = execute(kernel, 'print_symbol_table', dict(payload), dict(options or ()))
    return result


# ── Dispatch ──

_OP_MAP = {
    'print_asm': run_print_asm,
    'print_directives': run_print_directives,
    'print_symbol_table': run_print_symbol_table,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.codegen.assembler_emission and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.codegen.assembler_emission: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
