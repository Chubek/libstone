"""Reviewed native instruction-relocation forms supplementary to ArchML v1.

The ArchDB fingerprint is part of admission: custom architectures that merely
reuse a standard target's name cannot acquire these forms. No host assembler
or speculative opcode selection is used. Relocation field arithmetic itself
is performed by the ArchBFO descriptor evaluator, not by these templates.
"""
from dataclasses import dataclass
import re
from .expressions import integer, split_args, IDENT
from .native import Error

REVIEWED = {
    "AMD64": "f95d2a3e5d7e764ca418c2835e99b0d24506e7a7ca6e659b03eeb26f7eb55efe",
    "AArch64": "edae076b08a9d2968be547359abd2cf9c78d74574c5d5337cc7da04ccc77654a",
    "RISCV32": "1daaebef4b40adde1a2c3eaed78b0176b1d29c7ad6b9f16d20bc614235e82b81",
    "RISCV64": "e6d3031f6894420078dc15ab63eb8ec83ce751790d0327e0a8e229a476a86b08",
    "RISCV64IM": "c67d254e30755e71d1fa0a8551d5ea22e5f7a8559454627e2211e5a65911df7d",
}
MACHINE={"AMD64":62,"AArch64":183,"RISCV32":243,"RISCV64":243,"RISCV64IM":243}

@dataclass(frozen=True)
class Fixup:
    offset:int
    width:int
    expression:str
    elf:int
    coff:int|None=None
    macho:int|None=None
    bias:int=0 # Negative ELF addend adjustment, relative to field location.
    mode:str="pc" # pc, page, lo12, rvhigh, rvlow
    anchor:bool=False # paired RISC-V low12 reference to synthesized AUIPC label
    def kind(self,fmt):
        n=getattr(self,fmt)
        if n is None:raise Error(f"instruction relocation is not supported in {fmt}")
        return n

@dataclass(frozen=True)
class Instruction:
    name:str
    data:bytes
    fixups:tuple=()


def reviewed(db,fingerprint):return REVIEWED.get(db.get("architecture"))==fingerprint

def word(n):return n.to_bytes(4,"little")
def qword(a,b):return word(a)+word(b)
def fix(expr,elf,coff=None,macho=None,*,offset=0,width=4,bias=0,mode="pc",anchor=False):
    expr=expr.strip()
    if expr.startswith("@") or expr.startswith("#"):expr=expr[1:].strip()
    # Native AArch64 GAS lowering quotes identifiers to distinguish registers.
    if expr.startswith('"'):
        m=re.fullmatch(r'"([A-Za-z_.$][A-Za-z0-9_.$]*)"(.*)',expr)
        if not m:raise Error("invalid quoted instruction symbol")
        expr=m[1]+m[2]
    if not expr:raise Error("missing instruction target")
    return Fixup(offset,width,expr,elf,coff,macho,bias,mode,anchor)

def reg(db,raw,*,width=None,gas=False):
    r=raw.strip().lower()
    arch=db["architecture"]
    if arch=="AMD64":
        if gas:
            if not r.startswith("%"):raise Error("GAS register requires % prefix")
            r=r[1:]
        if width==32:
            low=("eax","ecx","edx","ebx","esp","ebp","esi","edi")
            if r in low:return low.index(r)
            if re.fullmatch(r"r(?:8|9|1[0-5])d",r):return int(r[1:-1])
            raise Error("expected AMD64 32-bit register")
    elif arch=="AArch64":
        if r=="sp" and width==64:return 31
        if r=="wsp" and width==32:return 31
        if width==32:
            if r=="wzr":return 31
            if re.fullmatch(r"w(?:[0-9]|[12][0-9]|30)",r):return int(r[1:])
            raise Error("expected AArch64 32-bit register")
    regs=db["registers"]
    if r in regs["aliases"]:return regs["aliases"][r]
    if re.fullmatch(re.escape(regs["prefix"])+r"[0-9]{1,2}",r):
        n=int(r[len(regs["prefix"]):]);
        if n<regs["count"]:return n
    raise Error(f"invalid native register {raw!r}")

# AMD64 condition codes, aliases intentionally sharing the same opcode.
XCC={}
for n,aliases in enumerate(("o","no","b c nae","ae nb nc","e z","ne nz","be na","a nbe","s","ns","p pe","np po","l nge","ge nl","le ng","g nle")):
    for alias in aliases.split():XCC["j"+alias]=n


def amd64(db,m,args,gas):
    if m in ("call","callq","jmp","jmpq") or m in XCC:
        if len(args)!=1:raise Error("expected one direct branch operand")
        expr=args[0]
        if expr.startswith("*") or expr.startswith("[") or expr.startswith("%") or expr.lower() in db["registers"]["aliases"]:return None
        plt=expr.endswith("@PLT")
        if plt:
            expr=expr[:-4]
            if m not in ("call","callq","jmp","jmpq"):raise Error("PLT modifier requires call/jmp")
        if m in XCC:opcode=bytes([0x0f,0x80+XCC[m]]);elf=2
        else:opcode=bytes([0xe8 if m.startswith("call") else 0xe9]);elf=4
        return Instruction(m,opcode+bytes(4),(fix(expr,elf,None if plt else 4,None if plt else 2,offset=len(opcode),bias=4),))
    # Only RIP-relative addressing is owned by this provider. Other memory
    # operands stay in the architecture codec or explicitly admitted GAS core.
    if m not in ("lea","leaq","mov","movq","movl"):return None
    if len(args)!=2:return None
    load=True;target=None;rawreg=None
    if gas:
        src,dst=args
        match=re.fullmatch(r"(.+)\(%rip\)",src)
        if match:target=match[1];rawreg=dst
        else:
            match=re.fullmatch(r"(.+)\(%rip\)",dst)
            if match:target=match[1];rawreg=src;load=False
    else:
        dst,src=args
        match=re.fullmatch(r"\[\s*rip\s*\+\s*(.+?)\s*\]",src,re.I)
        if match:target=match[1];rawreg=dst
        else:
            match=re.fullmatch(r"\[\s*rip\s*\+\s*(.+?)\s*\]",dst,re.I)
            if match:target=match[1];rawreg=src;load=False
    if target is None:return None
    if m.startswith("lea") and not load:raise Error("LEA requires a register destination")
    if "@GOT" in target:raise Error("GOT-relative instruction relocation requires a GOT provider")
    width=32 if m=="movl" else 64
    if not gas and m=="mov" and (re.fullmatch(r"e(?:ax|cx|dx|bx|sp|bp|si|di)|r(?:8|9|1[0-5])d",rawreg,re.I)):width=32
    r=reg(db,rawreg,width=width,gas=gas)
    rex=(0x48 if width==64 else 0x40)|(4 if r>=8 else 0)
    pre=bytes([rex]) if rex!=0x40 else b""
    opcode=0x8d if m.startswith("lea") else 0x8b if load else 0x89
    prefix=pre+bytes([opcode,0x05|((r&7)<<3)])
    return Instruction(m,prefix+bytes(4),(fix(target,2,4,1,offset=len(prefix),bias=4),))


ACC={"eq":0,"ne":1,"cs":2,"hs":2,"cc":3,"lo":3,"mi":4,"pl":5,"vs":6,"vc":7,
     "hi":8,"ls":9,"ge":10,"lt":11,"gt":12,"le":13,"al":14,"nv":15}

def a64(db,m,args):
    def one(base,expr,elf,coff=None,macho=None,mode="pc"):
        return Instruction(m,word(base),(fix(expr,elf,coff,macho,mode=mode),))
    if m in ("b","bl") or m.startswith("b."):
        if len(args)!=1:raise Error("expected one AArch64 branch target")
        if m=="b":return one(0x14000000,args[0],282,3,2)
        if m=="bl":return one(0x94000000,args[0],283,3,2)
        if m[2:] not in ACC:raise Error("unknown AArch64 branch condition")
        return one(0x54000000|ACC[m[2:]],args[0],280,15)
    if m in ("cbz","cbnz","tbz","tbnz"):
        test=m.startswith("tb")
        if len(args)!=(3 if test else 2):raise Error("invalid AArch64 register branch")
        r32=args[0].lower().startswith("w")
        if args[0].lower() in ("sp","wsp"):raise Error("SP is not a branch-test register")
        r=reg(db,args[0],width=32 if r32 else 64)
        if not test:return one(0x34000000|(0 if r32 else 1<<31)|((m=="cbnz")<<24)|r,args[1],280,15)
        bit=integer(args[1].lstrip("#"))
        if not 0<=bit<(32 if r32 else 64):raise Error("invalid AArch64 test bit")
        return one(0x36000000|((bit>>5)<<31)|((m=="tbnz")<<24)|((bit&31)<<19)|r,args[2],279,16)
    if m in ("adr","adrp"):
        if len(args)!=2:raise Error("expected address register and target")
        if args[0].lower() in ("sp","xzr","x31"):raise Error("ADR requires an ordinary destination register")
        r=reg(db,args[0],width=64);expr=args[1]
        if m=="adr":return one(0x10000000|r,expr,274,5)
        expr=expr.removesuffix("@PAGE").removeprefix(":pg_hi21:")
        if expr.startswith("@page(") and expr.endswith(")"):expr=expr[6:-1]
        return one(0x90000000|r,expr,275,4,3,"page")
    if m=="add" and len(args)==3:
        expr=args[2];tagged=False
        for tag in (":lo12:","#:lo12:"):
            if expr.startswith(tag):expr=expr[len(tag):];tagged=True;break
        if expr.endswith("@PAGEOFF"):expr=expr[:-8];tagged=True
        if expr.startswith("@lo12(") and expr.endswith(")"):expr=expr[6:-1];tagged=True
        if not tagged:return None
        if any(a.lower() in ("xzr","x31") for a in args[:2]):raise Error("ADD page offset permits SP, not XZR")
        rd,rn=(reg(db,a,width=64) for a in args[:2])
        return one(0x91000000|(rn<<5)|rd,expr,277,6,4,"lo12")
    if m=="ldr" and len(args)==2 and not args[1].startswith("["):
        r32=args[0].lower().startswith("w")
        if args[0].lower() in ("sp","wsp"):raise Error("literal load requires a general register")
        return one((0x18000000 if r32 else 0x58000000)|reg(db,args[0],width=32 if r32 else 64),args[1],273)
    if m in ("ret","br","blr"):
        if m=="ret" and not args:r=30
        elif len(args)==1:r=reg(db,args[0],width=64)
        else:raise Error("invalid AArch64 register branch")
        if r==31:raise Error("invalid AArch64 branch register")
        return Instruction(m,word({"ret":0xd65f0000,"br":0xd61f0000,"blr":0xd63f0000}[m]|(r<<5)))
    if m=="nop" and not args:return Instruction(m,word(0xd503201f))
    return None


RVCC={"beq":0,"bne":1,"blt":4,"bge":5,"bltu":6,"bgeu":7}
def rv(db,m,args):
    def r(a):return reg(db,a)
    def one(base,expr,elf,mode="pc"):
        return Instruction(m,word(base),(fix(expr,elf,mode=mode),))
    if m in ("j","jal"):
        if m=="j" and len(args)==1:rd=0;expr=args[0]
        elif m=="jal" and len(args)==1:rd=1;expr=args[0]
        elif m=="jal" and len(args)==2:rd=r(args[0]);expr=args[1]
        else:raise Error("invalid RISC-V jump")
        return one(0x6f|(rd<<7),expr,17)
    if m in RVCC:
        if len(args)!=3:raise Error("invalid RISC-V branch")
        return one(0x63|(RVCC[m]<<12)|(r(args[0])<<15)|(r(args[1])<<20),args[2],16)
    if m in ("beqz","bnez","bltz","bgez","blez","bgtz"):
        if len(args)!=2:raise Error("invalid RISC-V zero branch")
        cc=m[:-1];left,right=(0,r(args[0])) if m in ("blez","bgtz") else (r(args[0]),0)
        if m=="blez":cc="bge"
        if m=="bgtz":cc="blt"
        return one(0x63|(RVCC[cc]<<12)|(left<<15)|(right<<20),args[1],16)
    if m in ("call","tail"):
        if len(args)!=1:raise Error("invalid RISC-V call/tail")
        rd=1 if m=="call" else 0;temp=1 if m=="call" else 6
        return Instruction(m,qword(0x17|(temp<<7),0x67|(rd<<7)|(temp<<15)),(fix(args[0],19,width=8),))
    if m=="lla":
        if len(args)!=2:raise Error("invalid RISC-V lla")
        rd=r(args[0]);return Instruction(m,qword(0x17|(rd<<7),0x13|(rd<<7)|(rd<<15)),
            (fix(args[1],23,mode="rvhigh"),fix("__aa_pair",24,offset=4,mode="rvlow",anchor=True)))
    if m=="auipc" and len(args)==2:
        match=re.fullmatch(r"%pcrel_hi\((.+)\)",args[1])
        if match:return one(0x17|(r(args[0])<<7),match[1],23,"rvhigh")
    if m=="addi" and len(args)==3:
        match=re.fullmatch(r"%pcrel_lo\((.+)\)",args[2])
        if match:return one(0x13|(r(args[0])<<7)|(r(args[1])<<15),match[1],24,"rvlow")
    loads={"lb":0,"lh":1,"lw":2,"ld":3,"lbu":4,"lhu":5,"lwu":6}
    stores={"sb":0,"sh":1,"sw":2,"sd":3}
    if m in loads or m in stores or m=="jalr":
        if len(args)==2:
            match=re.fullmatch(r"%pcrel_lo\((.+)\)\(([^()]+)\)",args[1])
            if match:
                expr,base=match.groups();reg1=r(base);reg2=r(args[0])
                if db["address_width"]==32 and m in ("ld","lwu","sd"):raise Error("RV64 instruction in RV32")
                if m in stores:return one(0x23|(stores[m]<<12)|(reg1<<15)|(reg2<<20),expr,25,"rvlow")
                return one((0x67 if m=="jalr" else 0x03|(loads[m]<<12))|(reg2<<7)|(reg1<<15),expr,24,"rvlow")
    if m=="ret" and not args:return Instruction(m,word(0x00008067))
    return None


def instruction(db,fingerprint,text,syntax=None):
    if not reviewed(db,fingerprint):return None
    # The supplemental forms apply only to reviewed stock dialects (or the
    # canonical spelling), never to an unrelated custom syntax profile.
    allowed={"AMD64":("amd64-gas","amd64-intel"),"AArch64":("aarch64",),"RISCV64IM":("riscv64im-gas",),"RISCV64":("riscv64-gas",),"RISCV32":("riscv32-gas",)}
    if syntax is not None and syntax not in allowed.get(db["architecture"],()):return None
    m=re.fullmatch(r"([^\s]+)(?:\s+(.*))?",text.strip())
    if not m:return None
    mnemonic=m[1].lower();args=split_args(m[2] or "")
    arch=db["architecture"]
    if arch=="AMD64":return amd64(db,mnemonic,args,syntax=="amd64-gas" or (syntax is None and "%rip" in text))
    if arch=="AArch64":return a64(db,mnemonic,args)
    return rv(db,mnemonic,args)
