"""Finite Armv8-A A64 scalar forms used by the reviewed AAPCS64 backend.

Symbolic immediates and branches are handled by ArchASM's relocation provider.
This module is deliberately restricted to base/unsigned-displacement memory,
integer scalar data processing and scalar FP, using reviewed A64 bit fields.
The caller must validate the pinned architecture and syntax profile.
"""
import re
from dataclasses import dataclass


@dataclass(frozen=True)
class Reg:
    index: int
    cls: str
    sp: bool = False
    zr: bool = False


def _reg(s):
    if s in ("sp", "wsp"):
        return Reg(31, "x" if s == "sp" else "w", True)
    if s in ("xzr", "wzr"):
        return Reg(31, s[0], zr=True)
    m = re.fullmatch(r"([xwsdq])([0-9]|[12][0-9]|3[01])", s)
    if not m or m[1] in "xw" and m[2] == "31":
        raise ValueError("unsupported AArch64 register: " + s)
    return Reg(int(m[2]), m[1])


def _require(ok):
    if not ok:
        raise ValueError("invalid AArch64 scalar operands, register class or immediate extent")


def _int(s):
    _require(bool(re.fullmatch(r"#[+-]?(?:0[xX][0-9a-fA-F]+|[0-9]+)", s)))
    return int(s[1:], 0)


def _gp(r, sp=False, zr=True):
    return r.cls in "xw" and (sp or not r.sp) and (zr or not r.zr)


def _same(*rs, sp=False, zr=True):
    _require(all(_gp(r, sp, zr) and r.cls == rs[0].cls for r in rs))
    return rs[0].cls == "x"


def _r3(base, d, n, m):
    wide = _same(d, n, m)
    return base | (wide << 31) | m.index << 16 | n.index << 5 | d.index


def _word(v):
    return v.to_bytes(4, "little")


_CC = {"eq": 0, "ne": 1, "cs": 2, "hs": 2, "cc": 3, "lo": 3, "mi": 4, "pl": 5,
       "vs": 6, "vc": 7, "hi": 8, "ls": 9, "ge": 10, "lt": 11, "gt": 12, "le": 13}
_ARITH = {"add": 0x0b000000, "adds": 0x2b000000, "sub": 0x4b000000, "subs": 0x6b000000}
_LOGIC = {"and": 0x0a000000, "orr": 0x2a000000, "eor": 0x4a000000, "ands": 0x6a000000}
_R3 = {"lslv": 0x1ac02000, "lsrv": 0x1ac02400, "asrv": 0x1ac02800,
       "rorv": 0x1ac02c00, "udiv": 0x1ac00800, "sdiv": 0x1ac00c00, "mul": 0x1b007c00}
_MEMORY = {("str", "w"): (0xb9000000, 4), ("ldr", "w"): (0xb9400000, 4),
           ("str", "x"): (0xf9000000, 8), ("ldr", "x"): (0xf9400000, 8),
           ("strb", "w"): (0x39000000, 1), ("ldrb", "w"): (0x39400000, 1),
           ("ldrsb", "x"): (0x39800000, 1), ("ldrsb", "w"): (0x39c00000, 1),
           ("strh", "w"): (0x79000000, 2), ("ldrh", "w"): (0x79400000, 2),
           ("ldrsh", "x"): (0x79800000, 2), ("ldrsh", "w"): (0x79c00000, 2),
           ("ldrsw", "x"): (0xb9800000, 4), ("str", "s"): (0xbd000000, 4),
           ("ldr", "s"): (0xbd400000, 4), ("str", "d"): (0xfd000000, 8),
           ("ldr", "d"): (0xfd400000, 8), ("str", "q"): (0x3d800000, 16),
           ("ldr", "q"): (0x3dc00000, 16)}


def _split(s):
    # Only the single bracketed memory operand may contain commas.
    return [x.strip() for x in re.split(r",(?![^\[]*\])", s)] if s else []


def _shift(a, limit):
    m = re.fullmatch(r"(lsl|lsr|asr)\s+(#[^ ]+)", a)
    _require(m is not None)
    n = _int(m[2]); _require(0 <= n < limit)
    return {"lsl": 0, "lsr": 1, "asr": 2}[m[1]], n


def _fp_type(*rs):
    _require(all(r.cls == rs[0].cls and r.cls in "sd" for r in rs))
    return int(rs[0].cls == "d") << 22


def _logical_immediate(n, width):
    # Enumerate high-level repeated rotations of a nonempty non-full mask.
    # The encoding uses N:immr:imms as defined by Arm DecodeBitMasks.
    _require(0 <= n < (1 << width))
    for size in (2, 4, 8, 16, 32, 64):
        if size > width:
            break
        mask = (1 << size) - 1
        low = n & mask
        if sum(low << i for i in range(0, width, size)) != n:
            continue
        for run in range(1, size):
            v = (1 << run) - 1
            for rot in range(size):
                if ((v >> rot) | (v << ((size - rot) % size))) & mask == low:
                    return ((size == 64) << 22) | (rot << 16) | (((-(size * 2)) | (run - 1)) & 63) << 10
    raise ValueError("AArch64 logical immediate is not an encodable bitmask")


def encode_gas(line: str):
    fields = line.strip().split(None, 1)
    if not fields:
        return None
    op = fields[0].lower(); tail = fields[1] if len(fields) == 2 else ""
    if ":" in tail or "@" in tail or '"' in tail:
        return None  # relocation-bearing syntax must have been handled first
    # Branches with labels and symbolic immediates are not in this provider.
    args = _split(tail)
    if op in ("nop", "ret", "blr", "br", "brk", "svc"):
        if op == "nop":
            _require(not args); return _word(0xd503201f)
        if op in ("brk", "svc"):
            _require(len(args) == 1); v = _int(args[0]); _require(0 <= v < 65536)
            return _word((0xd4200000 if op == "brk" else 0xd4000001) | v << 5)
        if op == "ret" and not args:
            args = ["x30"]
        _require(len(args) == 1); r = _reg(args[0]); _require(r.cls == "x" and not r.sp and not r.zr)
        return _word({"br": 0xd61f0000, "blr": 0xd63f0000, "ret": 0xd65f0000}[op] | r.index << 5)
    if op in {"movz", "movk", "movn", "mov"}:
        _require(len(args) in (2, 3)); d = _reg(args[0]); _require(_gp(d, op == "mov"))
        if op == "mov" and not args[1].startswith("#"):
            _require(len(args) == 2); n = _reg(args[1]); wide = _same(d, n, sp=True)
            if d.sp or n.sp:
                _require(not d.zr and not n.zr)
                return _word(0x11000000 | wide << 31 | n.index << 5 | d.index)
            return _word(0x2a0003e0 | wide << 31 | n.index << 16 | d.index)
        _require(not d.sp); v = _int(args[1]); wide = int(d.cls == "x"); size = 64 if wide else 32
        if op == "mov":
            _require(len(args) == 2 and -(1 << (size-1)) <= v < 1<<size)
            word = v & ((1 << size)-1)
            for i in range(0, size, 16):
                if word >> i <= 0xffff and not word & ((1<<i)-1):
                    return _word(0x52800000 | wide<<31 | (i//16)<<21 | (word>>i)<<5 | d.index)
                inverted = word ^ ((1<<size)-1)
                if inverted >> i <= 0xffff and not inverted & ((1<<i)-1):
                    return _word(0x12800000 | wide<<31 | (i//16)<<21 | (inverted>>i)<<5 | d.index)
            return _word(0x320003e0 | wide<<31 | _logical_immediate(word, size) | d.index)
        _require(0 <= v < 65536); shift = 0
        if len(args) == 3:
            kind, shift = _shift(args[2], size); _require(kind == 0 and shift % 16 == 0)
        return _word({"movz": 0x52800000, "movk": 0x72800000, "movn": 0x12800000}[op] |
                     wide << 31 | (shift//16) << 21 | v << 5 | d.index)
    if op in _ARITH or op in ("cmp", "cmn"):
        if op in ("cmp", "cmn"):
            _require(len(args) in (2, 3)); n = _reg(args[0]); args = [n.cls+"zr", *args]; op = "subs" if op == "cmp" else "adds"
        _require(len(args) in (3, 4)); d, n = map(_reg, args[:2]); setflags = op.endswith("s")
        if args[2].startswith("#"):
            wide = _same(d, n, sp=True); _require(not n.zr and (not d.sp if setflags else not d.zr))
            imm = _int(args[2]); _require(0 <= imm <= 4095); shift = 0
            if len(args) == 4:
                k, v = _shift(args[3], 64 if wide else 32); _require(k == 0 and v == 12); shift = 1
            return _word((_ARITH[op] & 0x60000000) | 0x11000000 | wide << 31 | shift << 22 | imm << 10 | n.index << 5 | d.index)
        m = _reg(args[2]); wide = _same(d, n, m, sp=True)
        if len(args) == 4 and args[3] in ("uxtx", "uxtw"):
            _require(not m.sp and not n.zr and (not d.sp if setflags else not d.zr))
            _require(args[3] == ("uxtx" if wide else "uxtw"))
            return _word(_ARITH[op] | wide<<31 | 1<<21 | m.index<<16 | (3 if wide else 2)<<13 | n.index<<5 | d.index)
        _require(not any(r.sp for r in (d,n,m)))
        sh, imm = _shift(args[3], 64 if wide else 32) if len(args) == 4 else (0,0)
        return _word(_r3(_ARITH[op], d,n,m) | sh<<22 | imm<<10)
    if op in _LOGIC:
        _require(len(args) in (3,4)); d,n = map(_reg,args[:2]); wide = _same(d,n)
        if args[2].startswith("#"):
            _require(len(args) == 3)
            return _word(0x12000000 | (_LOGIC[op] & 0x60000000) | wide<<31 | _logical_immediate(_int(args[2]),64 if wide else 32) | n.index<<5 | d.index)
        m = _reg(args[2]); sh, imm = _shift(args[3],64 if wide else 32) if len(args)==4 else (0,0)
        return _word(_r3(_LOGIC[op],d,n,m) | sh<<22 | imm<<10)
    if op in _R3:
        _require(len(args)==3); return _word(_r3(_R3[op],*map(_reg,args)))
    if op == "smulh":
        _require(len(args)==3); d,n,m = map(_reg,args); _require(_same(d,n,m))
        return _word(0x9b407c00 | m.index<<16 | n.index<<5 | d.index)
    if op == "msub":
        _require(len(args)==4); d,n,m,a = map(_reg,args); _same(d,n,m,a)
        return _word(_r3(0x1b008000,d,n,m) | a.index<<10)
    if op in ("lsl", "lsr", "asr", "sbfx", "ubfx"):
        _require(len(args)==(4 if op.endswith("bfx") else 3)); d,n = map(_reg,args[:2]); wide = _same(d,n); size = 64 if wide else 32
        v = _int(args[2]); _require(0<=v<size)
        if op == "lsl": immr,imms = (-v)%size, size-1-v
        elif op.endswith("bfx"):
            count = _int(args[3]); _require(1<=count<=size-v); immr,imms = v,v+count-1
        else: immr,imms = v,size-1
        return _word((0x13000000 if op in ("asr","sbfx") else 0x53000000) | wide<<31 | wide<<22 | immr<<16 | imms<<10 | n.index<<5 | d.index)
    if op in ("cset", "csinv"):
        if op == "cset":
            _require(len(args)==2); d=_reg(args[0]); _require(_gp(d) and args[1] in _CC)
            return _word(0x1a9f07e0 | (d.cls=="x")<<31 | (_CC[args[1]]^1)<<12 | d.index)
        _require(len(args)==4 and args[3] in _CC); d,n,m=map(_reg,args[:3]); wide=_same(d,n,m)
        return _word(0x5a800000 | wide<<31 | m.index<<16 | _CC[args[3]]<<12 | n.index<<5 | d.index)
    if op in {k[0] for k in _MEMORY}:
        _require(len(args)==2); r = _reg(args[0]); _require(not r.sp and (op,r.cls) in _MEMORY)
        mem = re.fullmatch(r"\[\s*([^,\]]+?)\s*(?:,\s*(#[^\]]+)\s*)?\]", args[1]); _require(mem is not None)
        base = _reg(mem[1].strip()); _require(base.cls=="x" and not base.zr)
        opcode, scale = _MEMORY[(op,r.cls)]; offset = _int(mem[2].strip()) if mem[2] else 0
        _require(0<=offset<=4095*scale and offset%scale==0)
        return _word(opcode | (offset//scale)<<10 | base.index<<5 | r.index)
    if op in ("fadd", "fsub", "fmul", "fdiv"):
        _require(len(args)==3); d,n,m = map(_reg,args); t=_fp_type(d,n,m)
        return _word({"fadd":0x1e202800,"fsub":0x1e203800,"fmul":0x1e200800,"fdiv":0x1e201800}[op] | t | m.index<<16 | n.index<<5 | d.index)
    if op in ("fcmp", "fcmpe"):
        _require(len(args)==2); n,m=map(_reg,args); t=_fp_type(n,m)
        return _word(0x1e202000 | t | m.index<<16 | n.index<<5 | (16 if op=="fcmpe" else 0))
    if op == "fcvt":
        _require(len(args)==2); d,n=map(_reg,args); _require({d.cls,n.cls}=={"s","d"})
        return _word((0x1e22c000 if d.cls=="d" else 0x1e624000) | n.index<<5 | d.index)
    if op in ("scvtf","ucvtf","fcvtzs","fcvtzu","fmov"):
        _require(len(args)==2); d,n=map(_reg,args)
        if op in ("scvtf","ucvtf"):
            _require(d.cls in "sd" and _gp(n)); return _word((0x1e220000 if op=="scvtf" else 0x1e230000) | (n.cls=="x")<<31 | (d.cls=="d")<<22 | n.index<<5 | d.index)
        if op in ("fcvtzs","fcvtzu"):
            _require(n.cls in "sd" and _gp(d)); return _word((0x1e380000 if op=="fcvtzs" else 0x1e390000) | (d.cls=="x")<<31 | (n.cls=="d")<<22 | n.index<<5 | d.index)
        if (d.cls,n.cls) in (("w","s"),("x","d")):
            _require(_gp(d)); return _word(0x1e260000 | (d.cls=="x")*0x80400000 | n.index<<5 | d.index)
        if (d.cls,n.cls) in (("s","w"),("d","x")):
            _require(_gp(n)); return _word(0x1e270000 | (n.cls=="x")*0x80400000 | n.index<<5 | d.index)
        _fp_type(d,n); return _word(0x1e204000 | (d.cls=="d")<<22 | n.index<<5 | d.index)
    return None
