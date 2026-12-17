"""AMD64/x86-64 instruction encoding with ModR/M, SIB, REX, VEX, and EVEX prefix handling."""

from __future__ import annotations

import json
import sys
from typing import Any, Mapping, Sequence

from domainlet.bekern._common import BackendInputError
from domainlet.bekern._engine import execute
from domainlet.bekern._kernelkit import make_bekern_kernel


KERNEL = make_bekern_kernel(
    'bekern.arch.amd64_encoding',
    category='arch',
    stage='backend',
    operations=('encode_x86', 'encode_vex', 'encode_modrm', 'validate_domas_instruction',),
    input_types=('x86_mir',),
    output_types=('binary',),
    description='AMD64/x86-64 instruction encoding with ModR/M, SIB, REX, VEX, and EVEX prefix handling.',
)
ADVERTISEMENT = KERNEL.advertisement

_DOMAS_BASELINE = {
    "nop", "ret", "int3", "syscall",
    "push", "pop", "inc", "dec", "not", "neg", "idiv", "div",
    "call", "jmp", "je", "jne", "jg", "jge", "jl", "jle", "ja", "jae", "jb", "jbe",
    "mov", "add", "sub", "and", "or", "xor", "cmp", "imul", "shl", "shr", "sar",
    "lea", "test", "movsx", "movzx",
    "sete", "setne", "setg", "setge", "setl", "setle",
    "cmovne", "cmove",
}


def _parse_instruction(text: str) -> tuple[str, list[str]]:
    """Parse the small textual instruction contract used by DomAS."""
    text = str(text).strip()
    if not text:
        raise BackendInputError("encode_x86: empty instruction")
    mnemonic, _, operands = text.partition(" ")
    args = [item.strip() for item in operands.split(",")] if operands.strip() else []
    return mnemonic.lower(), args


def _regno(name: str) -> int:
    names = ["rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"] + [f"r{i}" for i in range(8, 16)]
    aliases = {f"e{name[1:]}" if name.startswith("r") else name: name for name in names}
    aliases.update({"eax": "rax", "ecx": "rcx", "edx": "rdx", "ebx": "rbx", "esp": "rsp", "ebp": "rbp", "esi": "rsi", "edi": "rdi"})
    canonical = aliases.get(name.lower(), name.lower())
    if canonical not in names:
        raise BackendInputError(f"unknown register {name!r}")
    return names.index(canonical)


def _imm(value: str) -> int:
    try:
        return int(value, 0)
    except ValueError as exc:
        raise BackendInputError(f"invalid immediate {value!r}") from exc


def _rex(*, w: bool = True, r: int = 0, b: int = 0) -> int:
    return 0x40 | (0x08 if w else 0) | (0x04 if r >= 8 else 0) | (0x01 if b >= 8 else 0)


def _modrm(reg: int, rm: int) -> int:
    return 0xC0 | ((reg & 7) << 3) | (rm & 7)


def _encode_instruction(text: str) -> dict[str, Any]:
    """Encode DomAS baseline instructions in the Domainlet backend.

    The result deliberately carries relocations separately so the generated
    Lua script can materialize them without a second native encoder.
    """
    mnemonic, args = _parse_instruction(text)
    if mnemonic not in _DOMAS_BASELINE:
        raise BackendInputError(f"unknown instruction {mnemonic!r} for DomAS x86-64 backend")
    out: list[int] = []
    relocations: list[dict[str, Any]] = []
    if mnemonic == "nop" and not args: out = [0x90]
    elif mnemonic == "ret" and not args: out = [0xC3]
    elif mnemonic == "int3" and not args: out = [0xCC]
    elif mnemonic == "syscall" and not args: out = [0x0F, 0x05]
    elif mnemonic in {"call", "jmp"} and len(args) == 1:
        out = [0xE8 if mnemonic == "call" else 0xE9, 0, 0, 0, 0]
        relocations = [{"type": "pc32", "symbol": args[0], "offset": 1, "addend": -4}]
    elif mnemonic in {"je", "jne", "jg", "jge", "jl", "jle", "ja", "jae", "jb", "jbe"} and len(args) == 1:
        opcodes = {"je": 0x84, "jne": 0x85, "jg": 0x8F, "jge": 0x8D, "jl": 0x8C, "jle": 0x8E, "ja": 0x87, "jae": 0x83, "jb": 0x82, "jbe": 0x86}
        out = [0x0F, opcodes[mnemonic], 0, 0, 0, 0]
        relocations = [{"type": "pc32", "symbol": args[0], "offset": 2, "addend": -4}]
    elif mnemonic in {"push", "pop"} and len(args) == 1:
        reg = _regno(args[0]); out = ([0x41] if reg >= 8 else []) + [(0x50 if mnemonic == "push" else 0x58) + (reg & 7)]
    elif mnemonic == "mov" and len(args) == 2:
        dst, src = args
        d = _regno(dst)
        if src.lower().startswith(("0x", "-0x")) or src.lstrip("-+").isdigit():
            out = [_rex(b=d), 0xB8 + (d & 7), *_imm(src).to_bytes(8, "little", signed=True)]
        else:
            s = _regno(src); out = [_rex(r=s, b=d), 0x89, _modrm(s, d)]
    elif mnemonic in {"add", "sub", "and", "or", "xor", "cmp", "test"} and len(args) == 2:
        d, s = _regno(args[0]), _regno(args[1])
        opcodes = {"add": 0x01, "sub": 0x29, "and": 0x21, "or": 0x09, "xor": 0x31, "cmp": 0x39, "test": 0x85}
        out = [_rex(r=s, b=d), opcodes[mnemonic], _modrm(s, d)]
    elif mnemonic == "imul" and len(args) == 2:
        d, s = _regno(args[0]), _regno(args[1]); out = [_rex(r=d, b=s), 0x0F, 0xAF, _modrm(d, s)]
    else:
        raise BackendInputError(f"unsupported DomAS operand form: {text!r}")
    return {"bytes": out, "hex": bytes(out).hex(), "relocations": relocations, "size": len(out), "instruction": text}


def get_advertisement():
    """Return a defensive copy of the kernel advertisement."""
    return dict(ADVERTISEMENT)


# ── Operation handlers ──


def run_encode_x86(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_x86: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_x86: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_x86: options must be a mapping")
    instruction = payload.get("instruction")
    if instruction is None:
        instructions = payload.get("instructions")
        if isinstance(instructions, (list, tuple)):
            encoded = [_encode_instruction(str(item)) for item in instructions]
            return {
                "bytes": [byte for item in encoded for byte in item["bytes"]],
                "hex": "".join(item["hex"] for item in encoded),
                "instructions": encoded,
                "relocations": [reloc for item in encoded for reloc in item["relocations"]],
            }
        return execute(kernel, 'encode_x86', dict(payload), dict(options or ()))
    return _encode_instruction(str(instruction))

def run_encode_vex(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_vex: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_vex: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_vex: options must be a mapping")
    result = execute(kernel, 'encode_vex', dict(payload), dict(options or ()))
    return result

def run_encode_modrm(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """encode_modrm: apply architecture-specific encoding or ABI rules."""
    # Validate required input contract
    if not isinstance(payload, Mapping):
        raise BackendInputError("encode_modrm: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("encode_modrm: options must be a mapping")
    result = execute(kernel, 'encode_modrm', dict(payload), dict(options or ()))
    return result

def run_validate_domas_instruction(
    kernel,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """validate_domas_instruction: validate DomAS x86-64 mnemonic support."""
    if not isinstance(payload, Mapping):
        raise BackendInputError("validate_domas_instruction: payload must be a mapping")
    if not isinstance(options, Mapping):
        raise BackendInputError("validate_domas_instruction: options must be a mapping")
    mnemonic = str(payload.get("mnemonic", "")).strip().lower()
    if not mnemonic:
        raise BackendInputError("validate_domas_instruction: missing mnemonic")
    if mnemonic not in _DOMAS_BASELINE:
        raise BackendInputError(f"unknown instruction {mnemonic!r} for DomAS x86-64 backend")
    return {
        "supported": True,
        "mnemonic": mnemonic,
        "arch": "x86-64",
        "backend": kernel.name,
    }


# ── Dispatch ──

_OP_MAP = {
    'encode_x86': run_encode_x86,
    'encode_vex': run_encode_vex,
    'encode_modrm': run_encode_modrm,
    'validate_domas_instruction': run_validate_domas_instruction,
}


def run(
    kernel,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any]:
    """Dispatch an operation for bekern.arch.amd64_encoding and return the result."""
    handler = _OP_MAP.get(operation)
    if handler is None:
        raise BackendInputError(
            f"bekern.arch.amd64_encoding: unknown operation {operation!r}; available: {sorted(_OP_MAP)}"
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
