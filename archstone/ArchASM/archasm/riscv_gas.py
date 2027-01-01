"""RV32I/RV64I[M] scalar GAS supplement from ArchBE's reviewed encoding table.

The caller qualifies the database, XLEN and M extension. The ordinary ArchML
codec remains authoritative for represented forms; this adapter handles the
backend's missing split store and ABI spelling forms without a host assembler.
All symbolic operands and section geometry belong to the relocation provider.
"""
import re
from archbe.irgen.native_target import _INSTRUCTIONS, _FORMS, _M_STEMS

_ALIASES = {name:i for i,name in enumerate(("zero ra sp gp tp t0 t1 t2 s0 s1 a0 a1 a2 a3 a4 a5 "
    "a6 a7 s2 s3 s4 s5 s6 s7 s8 s9 s10 s11 t3 t4 t5 t6").split())}
_ALIASES["fp"] = 8
_NUM = r"[+-]?(?:0[xX][0-9a-fA-F]+|[0-9]+)"


def _reg(name):
    if name in _ALIASES:
        return _ALIASES[name]
    if re.fullmatch(r"x(?:[0-9]|[12][0-9]|3[01])", name):
        return int(name[1:])
    raise ValueError("invalid RISC-V register: " + name)


def _int(text):
    if not re.fullmatch(_NUM, text):
        raise ValueError("invalid RISC-V immediate: " + text)
    return int(text, 0)


def _require(ok):
    if not ok:
        raise ValueError("invalid or out-of-range RISC-V scalar operands")


def encode_gas(line: str, *, xlen=64, has_m=False):
    _require(xlen in (32,64))
    tokens=line.strip().split(None,1)
    if not tokens:
        return None
    op=tokens[0].upper(); tail=tokens[1] if len(tokens)==2 else ""
    if "%" in tail or "@" in tail:
        return None
    args=[a.strip() for a in tail.split(",")] if tail else []
    if op in ("NOP", "MV", "NOT", "NEG", "RET", "JR", "LI"):
        if op == "NOP": _require(not args); op,args="ADDI",["x0","x0","0"]
        elif op == "RET": _require(not args); op,args="JALR",["x0","0(x1)"]
        elif op == "JR": _require(len(args)==1); op,args="JALR",["x0",f"0({args[0]})"]
        elif op == "MV": _require(len(args)==2); op,args="ADDI",[*args,"0"]
        elif op == "NOT": _require(len(args)==2); op,args="XORI",[*args,"-1"]
        elif op == "NEG": _require(len(args)==2); op,args="SUB",[args[0],"x0",args[1]]
        elif op == "LI": _require(len(args)==2); op,args="ADDI",[args[0],"x0",args[1]]
    extra={"LUI":("U",0x37,None), "XORI":("I",0x4013,None), "ORI":("I",0x6013,None),
           "ANDI":("I",0x7013,None), "SLTI":("I",0x2013,None), "SLTIU":("I",0x3013,None),
           "SRLI":("SHIFT",0x5013,None), "SRAI":("SHIFT",0x40005013,None),
           "ECALL":("SYS",0x73,None)}
    info=_INSTRUCTIONS.get(op) or extra.get(op)
    if not info or info[0] in ("B","J"):
        return None
    if op in _M_STEMS and not has_m:
        raise ValueError("RISC-V form requires the M extension")
    if xlen==32 and op in ("LD","SD","LWU"):
        raise ValueError("RISC-V form requires XLEN=64")
    form, word, _ = info; model=_FORMS[form]
    if form == "SYS": _require(not args); values={}
    elif form == "R":
        _require(len(args)==3); values=dict(zip(("rd","rs1","rs2"),map(_reg,args)))
    elif form == "U":
        _require(len(args)==2); imm=_int(args[1]); _require(-(1<<19)<=imm<(1<<20)); values={"rd":_reg(args[0]),"imm":imm&0xfffff}
    elif form in ("I","SHIFT"):
        _require(len(args)==3); imm=_int(args[2]); _require(0<=imm<xlen if form=="SHIFT" else -2048<=imm<=2047)
        values={"rd":_reg(args[0]),"rs1":_reg(args[1]),"shamt" if form=="SHIFT" else "imm":imm}
    elif form in ("ADDR","S"):
        _require(len(args)==2); m=re.fullmatch(rf"({_NUM})?\(([a-z0-9]+)\)",args[1]); _require(m is not None)
        imm=_int(m[1]) if m[1] else 0; _require(-2048<=imm<=2047)
        values={"rd" if form=="ADDR" else "rs2":_reg(args[0]),"rs1":_reg(m[2]),"imm":imm}
    else: raise ValueError("unsupported reviewed RISC-V form")
    encoded=word
    for operand, lsb, width, source_lsb in model.fields:
        encoded |= ((values[operand] >> source_lsb) & ((1<<width)-1)) << lsb
    if encoded & model.mask() != word:
        raise ValueError("RISC-V operands overlap fixed encoding bits")
    return encoded.to_bytes(4,"little")
