"""Reviewed AMD64 integer/scalar GAS forms emitted by ArchBE's SysV backend.

This is a finite supplemental native provider, not a second ArchML catalogue.
The caller must qualify the exact ArchDB and select the AMD64 GAS dialect.
It accepts only the register and base+displacement forms below. All symbolic
operands (including RIP-relative addressing) belong to the relocation provider.
"""
from dataclasses import dataclass
import re


@dataclass(frozen=True)
class Reg:
    index: int
    bits: int
    vector: bool = False


@dataclass(frozen=True)
class Mem:
    base: Reg
    disp: int


@dataclass(frozen=True)
class Imm:
    value: int


REGS = {}
for bits, names in ((8, "al cl dl bl spl bpl sil dil"),
                    (16, "ax cx dx bx sp bp si di"),
                    (32, "eax ecx edx ebx esp ebp esi edi"),
                    (64, "rax rcx rdx rbx rsp rbp rsi rdi")):
    for i, name in enumerate(names.split()):
        REGS["%" + name] = Reg(i, bits)
    for i in range(8, 16):
        REGS["%r" + str(i) + {8: "b", 16: "w", 32: "d", 64: ""}[bits]] = Reg(i, bits)
for i in range(16):
    REGS[f"%xmm{i}"] = Reg(i, 128, True)


# Intel SDM Vol. 2 / AMD APM baseline legacy encodings. Each tuple lists
# group-1 op extension and register-to-r/m opcode base. No guessed opcodes.
ALU = {"add": (0, 0x00), "or": (1, 0x08), "adc": (2, 0x10),
       "sbb": (3, 0x18), "and": (4, 0x20), "sub": (5, 0x28),
       "xor": (6, 0x30), "cmp": (7, 0x38)}
GROUP3 = {"not": 2, "neg": 3, "mul": 4, "imul": 5, "div": 6, "idiv": 7}
SHIFT = {"rol": 0, "ror": 1, "shl": 4, "sal": 4, "shr": 5, "sar": 7}
CC = {"o": 0, "no": 1, "b": 2, "c": 2, "nae": 2, "ae": 3, "nb": 3,
      "nc": 3, "e": 4, "z": 4, "ne": 5, "nz": 5, "be": 6, "na": 6,
      "a": 7, "nbe": 7, "s": 8, "ns": 9, "p": 10, "pe": 10, "np": 11,
      "po": 11, "l": 12, "nge": 12, "ge": 13, "nl": 13, "le": 14,
      "ng": 14, "g": 15, "nle": 15}
FIXED = {"ret": b"\xc3", "retq": b"\xc3", "nop": b"\x90", "syscall": b"\x0f\x05",
         "int3": b"\xcc", "ud2": b"\x0f\x0b", "cqto": b"\x48\x99",
         "cltd": b"\x99", "leave": b"\xc9", "leaveq": b"\xc9"}
_WIDTH = {"b": 8, "w": 16, "l": 32, "q": 64}
_NUM = r"[+-]?(?:0[xX][0-9a-fA-F]+|[0-9]+)"


def _number(s):
    if not re.fullmatch(_NUM, s):
        raise ValueError("unsupported AMD64 GAS immediate/displacement")
    # Decimal leading zero is intentionally not accepted as octal.
    raw = s.lstrip("+-")
    if len(raw) > 1 and raw[0] == "0" and raw[1] not in "xX":
        raise ValueError("ambiguous AMD64 GAS numeric radix")
    return int(s, 0)


def _operand(s):
    s = s.strip()
    if s in REGS:
        return REGS[s]
    if s.startswith("$"):
        return Imm(_number(s[1:]))
    m = re.fullmatch(rf"({_NUM})?\((%[a-z0-9]+)\)", s)
    if m and m[2] in REGS:
        base = REGS[m[2]]
        if base.bits != 64 or base.vector:
            raise ValueError("AMD64 memory requires 64-bit base register")
        return Mem(base, _number(m[1]) if m[1] else 0)
    raise ValueError("unsupported AMD64 GAS operand: " + s)


def _bits(n, width, *, signed=False):
    lo = -(1 << (width - 1)); hi = (1 << (width - 1)) - 1 if signed else (1 << width) - 1
    if not lo <= n <= hi:
        raise ValueError(f"AMD64 operand out of {width}-bit range")
    return (n & ((1 << width) - 1)).to_bytes(width // 8, "little")


def _signed_pattern(n, width):
    _bits(n, width)
    v = n & ((1 << width) - 1)
    return v - (1 << width) if v >= 1 << (width - 1) else v


def _reg(r, bits):
    return isinstance(r, Reg) and not r.vector and r.bits == bits


def _rm(r, bits):
    return isinstance(r, Mem) or _reg(r, bits)


def _require(ok):
    if not ok:
        raise ValueError("invalid operand types/widths for AMD64 GAS form")


def _rex(w, r=0, b=0, force=False):
    rex = 0x40 | (int(w) << 3) | ((r >> 3) << 2) | (b >> 3)
    return bytes([rex]) if rex != 0x40 or force else b""


def _byte_reg(r):
    return isinstance(r, Reg) and not r.vector and r.bits == 8 and r.index >= 4


def _modrm(opcode, reg_field, rm, width, *, src_reg=None, prefix=None, rex_w=None):
    """Legacy opcode, ModRM and optional SIB for non-indexed 64-bit base."""
    _require(0 <= reg_field <= 15 and isinstance(rm, (Reg, Mem)))
    prefix = (b"\x66" if width == 16 else b"") if prefix is None else prefix
    w = width == 64 if rex_w is None else rex_w
    b = rm.index if isinstance(rm, Reg) else rm.base.index
    raw = prefix + _rex(w, reg_field, b, _byte_reg(src_reg) or _byte_reg(rm)) + opcode
    low = b & 7
    if isinstance(rm, Reg):
        return raw + bytes([0xc0 | ((reg_field & 7) << 3) | low])
    disp = rm.disp
    if disp == 0 and low != 5:
        mod, tail = 0, b""
    elif -128 <= disp <= 127:
        mod, tail = 1, _bits(disp, 8, signed=True)
    else:
        mod, tail = 2, _bits(disp, 32, signed=True)
    # RSP/R12 requires a SIB with index=none, scale=1, and its own base.
    return raw + bytes([(mod << 6) | ((reg_field & 7) << 3) | low]) + (b"\x24" if low == 4 else b"") + tail


def _mov(name, args, bits):
    _require(len(args) == 2)
    src, dst = args
    if name == "movabsq":
        _require(isinstance(src, Imm) and _reg(dst, 64))
        return _rex(True, b=dst.index) + bytes([0xb8 | (dst.index & 7)]) + _bits(src.value, 64)
    if isinstance(src, Imm):
        _require(_rm(dst, bits))
        if _reg(dst, bits) and bits != 64:
            p = b"\x66" if bits == 16 else b""
            return p + _rex(False, b=dst.index, force=_byte_reg(dst)) + bytes([(0xb0 if bits == 8 else 0xb8) | (dst.index & 7)]) + _bits(src.value, bits)
        n = _signed_pattern(src.value, bits) if bits == 64 else src.value
        return _modrm(bytes([0xc6 if bits == 8 else 0xc7]), 0, dst, bits) + _bits(n, 32 if bits == 64 else bits, signed=bits == 64)
    if _reg(src, bits) and _rm(dst, bits):
        return _modrm(bytes([0x88 if bits == 8 else 0x89]), src.index, dst, bits, src_reg=src)
    if isinstance(src, Mem) and _reg(dst, bits):
        return _modrm(bytes([0x8a if bits == 8 else 0x8b]), dst.index, src, bits, src_reg=dst)
    raise ValueError("unsupported AMD64 GAS mov operands")


def _alu(root, args, bits):
    _require(len(args) == 2)
    src, dst = args; group, opcode = ALU[root]
    if isinstance(src, Imm):
        _require(_rm(dst, bits))
        n = _signed_pattern(src.value, bits)
        if bits == 8:
            return _modrm(b"\x80", group, dst, bits) + _bits(n, 8, signed=True)
        if -128 <= n <= 127:
            return _modrm(b"\x83", group, dst, bits) + _bits(n, 8, signed=True)
        if n < -(1 << 31) or n > (1 << 31)-1:
            raise ValueError("AMD64 qword arithmetic immediate needs a sign-extended imm32")
        # GAS prefers the dedicated accumulator opcode for non-imm8.
        if _reg(dst, bits) and dst.index == 0:
            p = (b"\x66" if bits == 16 else b"") + _rex(bits == 64)
            return p + bytes([opcode+5]) + _bits(n, min(bits, 32), signed=True)
        return _modrm(b"\x81", group, dst, bits) + _bits(n, min(bits, 32), signed=True)
    if _reg(src, bits) and _rm(dst, bits):
        return _modrm(bytes([opcode + int(bits != 8)]), src.index, dst, bits, src_reg=src)
    if isinstance(src, Mem) and _reg(dst, bits):
        return _modrm(bytes([opcode + 2 + int(bits != 8)]), dst.index, src, bits, src_reg=dst)
    raise ValueError("unsupported AMD64 GAS arithmetic operands")


def _sse(name, args):
    if len(args) != 2:
        return None
    a, b = args
    xmm = lambda x: isinstance(x, Reg) and x.vector
    xr = lambda x: xmm(x) or isinstance(x, Mem)
    if name in ("movss", "movsd", "movaps", "movapd"):
        p, load, store = {"movss": (b"\xf3", 0x10, 0x11), "movsd": (b"\xf2", 0x10, 0x11),
                          "movaps": (b"", 0x28, 0x29), "movapd": (b"\x66", 0x28, 0x29)}[name]
        if xr(a) and xmm(b):
            return _modrm(bytes([0x0f, load]), b.index, a, 128, prefix=p)
        if xmm(a) and isinstance(b, Mem):
            return _modrm(bytes([0x0f, store]), a.index, b, 128, prefix=p)
        raise ValueError("invalid SSE move operands")
    if name in ("movd", "movq") and (xmm(a) or xmm(b)):
        bits = 64 if name == "movq" else 32
        if xmm(b) and _rm(a, bits):
            return _modrm(b"\x0f\x6e", b.index, a, bits, prefix=b"\x66")
        if xmm(a) and _rm(b, bits):
            return _modrm(b"\x0f\x7e", a.index, b, bits, prefix=b"\x66")
        raise ValueError("unsupported SSE/GP move operands")
    m = re.fullmatch(r"(add|sub|mul|div|ucomi|comi)s([sd])", name)
    if m:
        _require(xr(a) and xmm(b))
        stem, kind = m.groups(); opcode = {"add": 0x58, "sub": 0x5c, "mul": 0x59, "div": 0x5e,
                                             "ucomi": 0x2e, "comi": 0x2f}[stem]
        p = (b"\x66" if kind == "d" else b"") if stem.endswith("comi") else (b"\xf2" if kind == "d" else b"\xf3")
        return _modrm(bytes([0x0f, opcode]), b.index, a, 128, prefix=p)
    m = re.fullmatch(r"cvtsi2s([sd])q", name)
    if m:
        _require(_rm(a, 64) and xmm(b))
        return _modrm(b"\x0f\x2a", b.index, a, 64, prefix=b"\xf2" if m[1] == "d" else b"\xf3")
    m = re.fullmatch(r"cvtts([sd])2siq", name)
    if m:
        _require(xr(a) and _reg(b, 64))
        return _modrm(b"\x0f\x2c", b.index, a, 64, prefix=b"\xf2" if m[1] == "d" else b"\xf3")
    if name in ("cvtss2sd", "cvtsd2ss"):
        _require(xr(a) and xmm(b))
        return _modrm(b"\x0f\x5a", b.index, a, 128, prefix=b"\xf3" if name == "cvtss2sd" else b"\xf2")
    return None


def encode_gas(line: str):
    """Return exact encoded bytes or None for a form outside this provider.

    Callers must try the symbolic relocation provider first. A recognized but
    invalid form raises ValueError rather than silently falling back.
    """
    fields = line.strip().split(None, 1)
    if not fields:
        return None
    name = fields[0].lower(); tail = fields[1].strip() if len(fields) == 2 else ""
    if name in FIXED:
        _require(not tail)
        return FIXED[name]
    if name in ("call", "callq", "jmp", "jmpq") and tail.startswith("*"):
        arg = _operand(tail[1:]); _require(_rm(arg, 64))
        return _modrm(b"\xff", 2 if name.startswith("call") else 4, arg, 64, rex_w=False)
    # The branch/RIP provider is responsible for symbols; do not interpret
    # arbitrary symbolic data or silently invent relocation opcodes here.
    if "%rip" in tail or "@" in tail:
        return None
    root, suffix = name[:-1], name[-1:]; bits = _WIDTH.get(suffix)
    extensions = {"movsbq": (8, 64, 0xbe), "movzbq": (8, 64, 0xb6),
                  "movswq": (16, 64, 0xbf), "movzwq": (16, 64, 0xb7),
                  "movsbl": (8, 32, 0xbe), "movzbl": (8, 32, 0xb6),
                  "movswl": (16, 32, 0xbf), "movzwl": (16, 32, 0xb7),
                  "movslq": (32, 64, 0x63)}
    sse_name = name in {"movd", "movq", "movss", "movsd", "movaps", "movapd", "cvtss2sd", "cvtsd2ss"} or bool(re.fullmatch(r"(?:add|sub|mul|div|ucomi|comi)s[sd]|cvtsi2s[sd]q|cvtts[sd]2siq", name))
    known = name in extensions or name == "movabsq" or name.startswith("set") and name[3:] in CC or (bits is not None and root in {*ALU, *GROUP3, *SHIFT, "mov", "lea", "test", "push", "pop", "btc"}) or sse_name
    if not known:
        return None
    args = [_operand(x) for x in tail.split(",")] if tail else []
    if sse_name:
        encoded = _sse(name, args)
        if encoded is not None:
            return encoded
    if name in extensions:
        _require(len(args) == 2)
        a, b = args; src_bits, dst_bits, opcode = extensions[name]
        _require(_rm(a, src_bits) and _reg(b, dst_bits))
        return _modrm(bytes([opcode]) if opcode == 0x63 else bytes([0x0f, opcode]), b.index, a, dst_bits, src_reg=b)
    if name == "movabsq" or root == "mov":
        return _mov(name, args, bits)
    if root in ALU:
        return _alu(root, args, bits)
    if root == "lea":
        _require(len(args) == 2 and bits in (32, 64) and isinstance(args[0], Mem) and _reg(args[1], bits))
        return _modrm(b"\x8d", args[1].index, args[0], bits)
    if root == "test":
        _require(len(args) == 2 and _reg(args[0], bits) and _rm(args[1], bits))
        return _modrm(bytes([0x84 if bits == 8 else 0x85]), args[0].index, args[1], bits, src_reg=args[0])
    if root == "imul" and len(args) == 2:
        _require(bits != 8 and _rm(args[0], bits) and _reg(args[1], bits))
        return _modrm(b"\x0f\xaf", args[1].index, args[0], bits, src_reg=args[1])
    if root in GROUP3:
        _require(len(args) == 1 and _rm(args[0], bits))
        return _modrm(bytes([0xf6 if bits == 8 else 0xf7]), GROUP3[root], args[0], bits)
    if root in SHIFT:
        _require(len(args) == 2 and _rm(args[1], bits))
        a, b = args; group = SHIFT[root]
        if isinstance(a, Imm):
            _require(0 <= a.value <= 255)
            if a.value == 1:
                return _modrm(bytes([0xd0 if bits == 8 else 0xd1]), group, b, bits)
            return _modrm(bytes([0xc0 if bits == 8 else 0xc1]), group, b, bits) + bytes([a.value])
        _require(a == REGS["%cl"])
        return _modrm(bytes([0xd2 if bits == 8 else 0xd3]), group, b, bits)
    if name.startswith("set") and name[3:] in CC:
        _require(len(args) == 1 and _rm(args[0], 8))
        return _modrm(bytes([0x0f, 0x90 | CC[name[3:]]]), 0, args[0], 8)
    if root in ("push", "pop"):
        _require(bits == 64 and len(args) == 1 and _reg(args[0], 64))
        r = args[0]
        return _rex(False, b=r.index) + bytes([(0x50 if root == "push" else 0x58) | (r.index & 7)])
    if root == "btc":
        _require(bits in (16,32,64) and len(args) == 2 and isinstance(args[0], Imm) and _rm(args[1], bits) and 0 <= args[0].value < bits)
        return _modrm(b"\x0f\xba", 7, args[1], bits) + bytes([args[0].value])
    raise ValueError("unsupported AMD64 GAS instruction form")
