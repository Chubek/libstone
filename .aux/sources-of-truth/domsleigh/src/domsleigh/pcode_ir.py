"""DomSLEIGH's typed, SSA-oriented intermediate representation.

The IR deliberately preserves SLEIGH concepts (varnodes, address spaces,
architectural state and p-code operations) while presenting a small compiler
friendly API.  It has two useful entry points:

* :func:`lower_pcode` lowers :mod:`domsleigh.pcode_ast` into IR.
* :class:`IRParse` parses the textual IR language using SLY.

The implementation is intentionally dependency-light: the only parser
runtime dependency is SLY, which is already a DomSLEIGH dependency.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from enum import Enum
from typing import Any, Iterable, Sequence

from sly import Lexer, Parser

from . import pcode_ast as pcode


# ---------------------------------------------------------------------------
# Types, spaces and architectural values
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class IRType:
    bits: int
    kind: str = "int"

    def __post_init__(self) -> None:
        if self.kind == "int" and self.bits <= 0:
            raise ValueError("integer IR types require a positive bit width")

    def __str__(self) -> str:
        if self.kind == "void":
            return "void"
        if self.kind == "bool":
            return "bool"
        if self.kind == "float":
            return f"f{self.bits}"
        return f"u{self.bits}"


class SpaceKind(str, Enum):
    CONSTANT = "constant"
    REGISTER = "register"
    RAM = "ram"
    ROM = "rom"
    UNIQUE = "unique"
    STACK = "stack"
    OTHER = "other"


@dataclass(frozen=True)
class AddressSpace:
    name: str
    kind: SpaceKind = SpaceKind.OTHER
    address_bits: int = 64
    word_size: int = 1
    default: bool = False
    read_only: bool = False

    def __str__(self) -> str:
        return self.name


@dataclass(frozen=True)
class Varnode:
    space: AddressSpace
    offset: int
    size: int  # bytes

    @property
    def bits(self) -> int:
        return self.size * 8

    def __str__(self) -> str:
        return f"{self.space.name}:{self.offset:#x}:{self.size}"


@dataclass(frozen=True)
class Register:
    name: str
    varnode: Varnode

    @property
    def type(self) -> IRType:
        return IRType(self.varnode.bits)


@dataclass(frozen=True)
class Value:
    id: int
    type: IRType
    name: str | None = None

    def __str__(self) -> str:
        return f"%{self.id}" if self.name is None else f"%{self.name}"


# ---------------------------------------------------------------------------
# Operations and CFG
# ---------------------------------------------------------------------------

class Opcode(str, Enum):
    CONST = "const"
    COPY = "copy"
    ADD = "add"
    SUB = "sub"
    MUL = "mul"
    DIV = "div"
    SDIV = "sdiv"
    REM = "rem"
    SREM = "srem"
    AND = "and"
    OR = "or"
    XOR = "xor"
    SHL = "shl"
    SHR = "shr"
    SSHR = "sshr"
    NEG = "neg"
    NOT = "not"
    BOOL_NOT = "bool.not"
    EQ = "eq"
    NE = "ne"
    ULT = "ult"
    ULE = "ule"
    UGT = "ugt"
    UGE = "uge"
    SLT = "slt"
    SLE = "sle"
    SGT = "sgt"
    SGE = "sge"
    ZEXT = "zext"
    SEXT = "sext"
    PIECE = "piece"
    SUBPIECE = "subpiece"
    BITRANGE = "bitrange"
    READ = "guest.read"
    WRITE = "guest.write"
    LOAD = "load"
    STORE = "store"
    USEROP = "userop"
    EXPORT = "export"
    PHI = "phi"


@dataclass
class Instruction:
    opcode: Opcode
    result: Value | None = None
    operands: tuple[Any, ...] = ()
    attrs: dict[str, Any] = field(default_factory=dict)

    def __str__(self) -> str:
        lhs = f"{self.result} = " if self.result else ""
        args = ", ".join(_format_operand(x) for x in self.operands)
        ty = f"<{self.result.type}>" if self.result else ""
        return f"{lhs}{self.opcode.value}{ty} {args}".rstrip()


@dataclass
class Terminator:
    opcode: str
    operands: tuple[Any, ...] = ()

    def __str__(self) -> str:
        return f"{self.opcode} " + ", ".join(_format_operand(x) for x in self.operands)


@dataclass
class BasicBlock:
    name: str
    function: "Function"
    instructions: list[Instruction] = field(default_factory=list)
    terminator: Terminator | None = None
    predecessors: list["BasicBlock"] = field(default_factory=list)
    successors: list["BasicBlock"] = field(default_factory=list)

    def emit(self, opcode: Opcode, *operands: Any, result_type: IRType | None = None,
             name: str | None = None, **attrs: Any) -> Value | None:
        if self.terminator is not None:
            raise ValueError(f"block {self.name!r} is already terminated")
        result = self.function.new_value(result_type, name) if result_type else None
        self.instructions.append(Instruction(opcode, result, tuple(operands), attrs))
        return result

    def const(self, value: int, bits: int) -> Value:
        return self.emit(Opcode.CONST, int(value), result_type=IRType(bits))  # type: ignore[return-value]

    def copy(self, value: Value) -> Value:
        return self.emit(Opcode.COPY, value, result_type=value.type)  # type: ignore[return-value]

    def push_node(self, node: Any) -> Value | None:
        """Small compatibility builder for stack-style clients.

        New code should prefer ``const()``, ``add()``, etc.; this method exists
        so an early DomSLEIGH IR prototype can migrate without a flag day.
        """
        if isinstance(node, tuple) and node and node[0] == "intlit":
            return self.const(node[1], node[2])
        if isinstance(node, Value):
            return node
        raise TypeError(f"unsupported IR node {node!r}")

    def seal_binop(self, opcode: Opcode) -> Value:
        if len(self.instructions) < 2:
            raise ValueError("seal_binop needs two preceding value-producing instructions")
        lhs_i, rhs_i = self.instructions[-2], self.instructions[-1]
        if lhs_i.result is None or rhs_i.result is None:
            raise ValueError("seal_binop operands must produce values")
        return self.binary(opcode, lhs_i.result, rhs_i.result)

    def binary(self, opcode: Opcode, lhs: Value, rhs: Value) -> Value:
        if lhs.type != rhs.type:
            raise TypeError(f"{opcode.value}: operand types differ: {lhs.type} vs {rhs.type}")
        return self.emit(opcode, lhs, rhs, result_type=lhs.type)  # type: ignore[return-value]

    def add(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.ADD, lhs, rhs)

    def sub(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.SUB, lhs, rhs)

    def mul(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.MUL, lhs, rhs)

    def and_(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.AND, lhs, rhs)

    def or_(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.OR, lhs, rhs)

    def xor(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.XOR, lhs, rhs)

    def shl(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.SHL, lhs, rhs)

    def shr(self, lhs: Value, rhs: Value) -> Value:
        return self.binary(Opcode.SHR, lhs, rhs)

    def read(self, reg: Register | Varnode) -> Value:
        varnode = reg.varnode if isinstance(reg, Register) else reg
        typ = reg.type if isinstance(reg, Register) else IRType(varnode.bits)
        return self.emit(Opcode.READ, reg, result_type=typ, space=varnode.space.name)  # type: ignore[return-value]

    def write(self, reg: Register | Varnode, value: Value) -> None:
        varnode = reg.varnode if isinstance(reg, Register) else reg
        self.emit(Opcode.WRITE, reg, value, space=varnode.space.name)

    def load(self, space: AddressSpace, address: Value, size: int) -> Value:
        return self.emit(Opcode.LOAD, address, result_type=IRType(size * 8), space=space.name, size=size)  # type: ignore[return-value]

    def store(self, space: AddressSpace, address: Value, value: Value, size: int) -> None:
        self.emit(Opcode.STORE, address, value, space=space.name, size=size)

    def ret(self, value: Value | None = None) -> None:
        self.terminate("ret", *((value,) if value is not None else ()))

    def jump(self, target: "BasicBlock") -> None:
        self.terminate("br", target)

    def branch(self, cond: Value, true: "BasicBlock", false: "BasicBlock") -> None:
        self.terminate("cbr", cond, true, false)

    def terminate(self, opcode: str, *operands: Any) -> None:
        if self.terminator is not None:
            raise ValueError(f"block {self.name!r} already has a terminator")
        self.terminator = Terminator(opcode, tuple(operands))
        for operand in operands:
            if isinstance(operand, BasicBlock) and operand not in self.successors:
                self.successors.append(operand)
                if self not in operand.predecessors:
                    operand.predecessors.append(self)


@dataclass
class Function:
    name: str
    module: "Module"
    params: list[Value] = field(default_factory=list)
    result_type: IRType | None = None
    blocks: list[BasicBlock] = field(default_factory=list)

    def new_value(self, typ: IRType | None, name: str | None = None) -> Value:
        if typ is None:
            raise ValueError("a result-producing instruction needs a type")
        value = Value(self.module.context.next_value_id(), typ, name)
        self.module.context._values[value.id] = value
        return value

    def param(self, name: str, bits: int) -> Value:
        value = self.new_value(IRType(bits), name)
        self.params.append(value)
        return value

    @property
    def args(self) -> tuple[Value, ...]:
        return tuple(self.params)

    def block(self, name: str) -> BasicBlock:
        if any(bb.name == name for bb in self.blocks):
            raise ValueError(f"duplicate basic block {name!r}")
        bb = BasicBlock(name, self)
        self.blocks.append(bb)
        return bb

    def entry(self) -> BasicBlock:
        return self.blocks[0] if self.blocks else self.block("entry")


@dataclass
class Module:
    name: str
    context: "IRContext"
    functions: list[Function] = field(default_factory=list)

    def new_label(self, name: str, function: Function) -> BasicBlock:
        return function.block(name)

    def function(self, name: str, params: Sequence[IRType] | None = None,
                 result: IRType | None = None) -> Function:
        if any(fn.name == name for fn in self.functions):
            raise ValueError(f"duplicate function {name!r}")
        fn = Function(name, self, result_type=result)
        self.functions.append(fn)
        for i, typ in enumerate(params or ()):
            fn.param(f"arg{i}", typ.bits)
        return fn

    def verify(self) -> None:
        verify_module(self)

    def __str__(self) -> str:
        return print_module(self)


# ---------------------------------------------------------------------------
# Context and architecture integration
# ---------------------------------------------------------------------------

class _Types:
    def __getattr__(self, name: str) -> IRType:
        if name.startswith("u") and name[1:].isdigit():
            return IRType(int(name[1:]))
        if name == "bool":
            return IRType(1, "bool")
        if name == "void":
            return IRType(0, "void")
        raise AttributeError(name)


class IRContext:
    """Owns uniqued architecture objects, modules and SSA value numbering."""

    def __init__(self, *, architecture: Any | None = None, processor: Any | None = None,
                 favor: Any | None = None):
        self.architecture = architecture
        self.processor = processor
        self.favor = favor
        self.types = _Types()
        self.spaces: dict[str, AddressSpace] = {}
        self.registers: dict[str, Register] = {}
        self.modules: list[Module] = []
        self._next_value = 0
        self._values: dict[int, Value] = {}
        self._install_architecture(architecture)

    def __enter__(self) -> "IRContext":
        return self

    def __exit__(self, exc_type, exc, tb) -> None:
        return None

    def next_value_id(self) -> int:
        value = self._next_value
        self._next_value += 1
        return value

    def module(self, name: str) -> Module:
        return self.new_module(name)

    def new_module(self, name: str) -> Module:
        module = Module(name, self)
        self.modules.append(module)
        return module

    def space(self, name: str, *, kind: SpaceKind | str = SpaceKind.OTHER,
              address_bits: int = 64, word_size: int = 1, default: bool = False,
              read_only: bool = False) -> AddressSpace:
        if name in self.spaces:
            return self.spaces[name]
        if isinstance(kind, str):
            kind = SpaceKind(kind)
        result = AddressSpace(name, kind, address_bits, word_size, default, read_only)
        self.spaces[name] = result
        return result

    def reg(self, name: str) -> Register:
        if name in self.registers:
            return self.registers[name]
        raise KeyError(f"unknown architecture register {name!r}")

    def register(self, name: str, *, space: str = "register", offset: int = 0,
                 size: int = 8) -> Register:
        sp = self.space(space, kind=SpaceKind.REGISTER)
        reg = Register(name, Varnode(sp, offset, size))
        self.registers[name] = reg
        return reg

    def _install_architecture(self, architecture: Any | None) -> None:
        if architecture is None:
            self.space("ram", kind=SpaceKind.RAM, default=True)
            self.space("register", kind=SpaceKind.REGISTER)
            self.space("unique", kind=SpaceKind.UNIQUE)
            return
        slaspec = getattr(architecture, "slaspec", None)
        for item in getattr(slaspec, "spaces", []) or []:
            kind_name = str(getattr(item, "space_type", "ram")).lower()
            kind = SpaceKind.RAM if kind_name == "ram" else (
                SpaceKind.ROM if kind_name == "rom" else SpaceKind.OTHER)
            self.space(getattr(item, "name"), kind=kind,
                       address_bits=int(getattr(item, "size", 8)) * 8,
                       word_size=int(getattr(item, "wordsize", 1)),
                       default=bool(getattr(item, "default", False)))
        self.space("register", kind=SpaceKind.REGISTER)
        self.space("unique", kind=SpaceKind.UNIQUE)
        for item in getattr(slaspec, "varnodes", []) or []:
            space = getattr(item, "space", None) or "register"
            self.register(getattr(item, "name"), space=space,
                          offset=int(getattr(item, "offset", 0)),
                          size=int(getattr(item, "size", 1)))


# ---------------------------------------------------------------------------
# Lowering p-code AST -> PCode-flavoured IR
# ---------------------------------------------------------------------------

_BINOPS = {
    "+": Opcode.ADD, "f+": Opcode.ADD, "-": Opcode.SUB, "f-": Opcode.SUB,
    "*": Opcode.MUL, "f*": Opcode.MUL, "/": Opcode.DIV, "f/": Opcode.DIV,
    "%": Opcode.REM, "s%": Opcode.SREM, "s/": Opcode.SDIV,
    "&": Opcode.AND, "|": Opcode.OR, "^": Opcode.XOR,
    "<<": Opcode.SHL, ">>": Opcode.SHR, "s>>": Opcode.SSHR,
    "==": Opcode.EQ, "f==": Opcode.EQ, "!=": Opcode.NE, "f!=": Opcode.NE,
    "<": Opcode.ULT, "f<": Opcode.ULT, "<=": Opcode.ULE, "f<=": Opcode.ULE,
    ">": Opcode.UGT, "f>": Opcode.UGT, ">=": Opcode.UGE, "f>=": Opcode.UGE,
    "s<": Opcode.SLT, "s<=": Opcode.SLE, "s>": Opcode.SGT, "s>=": Opcode.SGE,
}
_UNOPS = {"-": Opcode.NEG, "f-": Opcode.NEG, "~": Opcode.NOT, "!": Opcode.BOOL_NOT}


class PcodeLowerer:
    def __init__(self, context: IRContext, function: Function | None = None):
        self.ctx = context
        self.function = function
        self.bb = function.entry() if function else None
        self.locals: dict[str, Value] = {}
        self.labels: dict[str, BasicBlock] = {}
        self.pending: list[tuple[BasicBlock, pcode.Stmt]] = []

    def lower(self, statements: Iterable[pcode.Stmt], *, name: str = "pcode") -> Function:
        if self.function is None:
            mod = self.ctx.new_module(name)
            self.function = mod.function(name)
            self.bb = self.function.entry()
        for stmt in statements:
            self.statement(stmt)
        if self.bb is not None and self.bb.terminator is None:
            self.bb.terminate("fallthrough")
        self._resolve_cfg_targets()
        return self.function

    def expr(self, node: pcode.Expr) -> Value:
        assert self.bb is not None
        if isinstance(node, pcode.IntLit):
            return self.bb.const(node.value, 64)
        if isinstance(node, pcode.Ident):
            if node.name in self.locals:
                return self.locals[node.name]
            try:
                return self.bb.read(self.ctx.reg(node.name))
            except KeyError:
                # Unknown identifiers are modeled as symbolic guest state.
                reg = self.ctx.register(node.name, offset=0, size=8)
                return self.bb.read(reg)
        if isinstance(node, pcode.Sized):
            value = self.expr(node.expr)
            bits = node.size * 8
            if value.type.bits == bits:
                return value
            op = Opcode.ZEXT if value.type.bits < bits else Opcode.SUBPIECE
            return self.bb.emit(op, value, result_type=IRType(bits), size=node.size)  # type: ignore[return-value]
        if isinstance(node, pcode.BitRange):
            value = self.expr(node.expr)
            return self.bb.emit(Opcode.BITRANGE, value, result_type=IRType(node.nbits),
                                lsb=node.lsb, nbits=node.nbits)  # type: ignore[return-value]
        if isinstance(node, pcode.UnOp):
            value = self.expr(node.expr)
            return self.bb.emit(_UNOPS[node.op], value, result_type=value.type)  # type: ignore[return-value]
        if isinstance(node, pcode.BinOp):
            lhs, rhs = self.expr(node.lhs), self.expr(node.rhs)
            op = _BINOPS.get(node.op)
            if op is None:
                raise NotImplementedError(f"unsupported SLEIGH binary op {node.op!r}")
            if lhs.type != rhs.type:
                width = max(lhs.type.bits, rhs.type.bits)
                if lhs.type.bits != width:
                    lhs = self.bb.emit(Opcode.ZEXT, lhs, result_type=IRType(width))  # type: ignore[assignment]
                if rhs.type.bits != width:
                    rhs = self.bb.emit(Opcode.ZEXT, rhs, result_type=IRType(width))  # type: ignore[assignment]
            result = self.bb.binary(op, lhs, rhs)
            if op in {Opcode.EQ, Opcode.NE, Opcode.ULT, Opcode.ULE, Opcode.UGT, Opcode.UGE,
                       Opcode.SLT, Opcode.SLE, Opcode.SGT, Opcode.SGE}:
                # Comparison results are normalized to bool.
                result = Value(result.id, IRType(1, "bool"), result.name)
            self.function.module.context._values[result.id] = result
            self.bb.instructions[-1].result = result
            return result
        if isinstance(node, pcode.Call):
            args = tuple(self.expr(arg) for arg in node.args)
            return self.bb.emit(Opcode.USEROP, *args, result_type=IRType(64), name=node.name)  # type: ignore[return-value]
        if isinstance(node, pcode.Deref):
            addr = self.expr(node.addr)
            size = node.size or max(1, addr.type.bits // 8)
            space_name = node.space or self._default_space().name
            space = self.ctx.space(space_name)
            return self.bb.load(space, addr, size)
        if isinstance(node, pcode.Indirect):
            return self.expr(node.expr)
        if isinstance(node, pcode.LabelRef):
            raise TypeError("label references are only valid as control-flow targets")
        raise TypeError(f"unsupported p-code expression: {node!r}")

    def statement(self, stmt: pcode.Stmt) -> None:
        assert self.bb is not None
        if isinstance(stmt, pcode.LocalDecl):
            bits = (stmt.size or 8) * 8
            self.locals.setdefault(stmt.name, self.bb.const(0, bits))
        elif isinstance(stmt, pcode.Assign):
            value = self.expr(stmt.value)
            self._assign(stmt.target, value)
        elif isinstance(stmt, pcode.StoreAssign):
            addr = self.expr(stmt.deref.addr)
            value = self.expr(stmt.value)
            size = stmt.deref.size or max(1, value.type.bits // 8)
            self.bb.store(self.ctx.space(stmt.deref.space or self._default_space().name), addr, value, size)
        elif isinstance(stmt, pcode.ExprStmt):
            self.expr(stmt.expr)
        elif isinstance(stmt, pcode.Label):
            target = self.labels.get(stmt.name) or self.function.block(stmt.name)
            self.labels[stmt.name] = target
            if self.bb is not target:
                if self.bb.terminator is None:
                    self.bb.jump(target)
                self.bb = target
        elif isinstance(stmt, pcode.If):
            cond = self.expr(stmt.cond)
            target = self._target_block(stmt.target)
            fallthrough = self.function.block(f"after_{len(self.function.blocks)}")
            self.bb.branch(cond, target, fallthrough)
            self.bb = fallthrough
        elif isinstance(stmt, pcode.Goto):
            self.bb.jump(self._target_block(stmt.target))
            self.bb = self.function.block(f"after_{len(self.function.blocks)}")
        elif isinstance(stmt, pcode.CallStmt):
            target = stmt.target
            if isinstance(target, pcode.LabelRef):
                self.bb.terminate("call", self._target_block(target))
            else:
                self.bb.emit(Opcode.USEROP, self.expr(target), result_type=None)
        elif isinstance(stmt, pcode.Return):
            self.bb.ret(self.expr(stmt.value) if stmt.value is not None else None)
        elif isinstance(stmt, pcode.Export):
            value = self.expr(stmt.value)
            self.locals["$export"] = value
            self.bb.emit(Opcode.EXPORT, value)
        elif isinstance(stmt, pcode.Build):
            self.bb.emit(Opcode.USEROP, result_type=None, table=stmt.table)
        elif isinstance(stmt, pcode.CrossBuild):
            self.bb.emit(Opcode.USEROP, self.expr(stmt.varnode), result_type=None, table=stmt.table)
        else:
            raise TypeError(f"unsupported p-code statement: {stmt!r}")

    def _assign(self, target: pcode.Expr, value: Value) -> None:
        assert self.bb is not None
        if isinstance(target, pcode.Sized):
            self._assign(target.expr, value)
        elif isinstance(target, pcode.BitRange):
            base = self._lvalue_register(target.expr)
            self.bb.emit(Opcode.BITRANGE, base, value, lsb=target.lsb, nbits=target.nbits)
            self.bb.write(base, value)
        elif isinstance(target, pcode.Ident):
            if target.name in self.locals:
                self.locals[target.name] = value
            else:
                self.bb.write(self.ctx.reg(target.name) if target.name in self.ctx.registers
                              else self.ctx.register(target.name, size=max(1, value.type.bits // 8)), value)
        else:
            raise TypeError(f"unsupported assignment target: {target!r}")

    def _lvalue_register(self, expr: pcode.Expr) -> Register:
        if not isinstance(expr, pcode.Ident):
            raise TypeError("bit-range assignment requires a register/local identifier")
        return self.ctx.reg(expr.name) if expr.name in self.ctx.registers else self.ctx.register(expr.name, size=8)

    def _target_block(self, target: pcode.Expr) -> BasicBlock:
        if isinstance(target, pcode.LabelRef):
            return self.labels.setdefault(target.name, self.function.block(target.name))
        # Computed targets are preserved as an indirect terminator target.
        return self.function.block("indirect")

    def _resolve_cfg_targets(self) -> None:
        # Named blocks are already wired by BasicBlock.jump/branch. Indirect
        # targets intentionally remain represented by a synthetic block.
        return None

    def _default_space(self) -> AddressSpace:
        for space in self.ctx.spaces.values():
            if space.default:
                return space
        return self.ctx.space("ram", kind=SpaceKind.RAM, default=True)


def lower_pcode(statements: Iterable[pcode.Stmt], *, context: IRContext,
                function: Function | None = None, name: str = "pcode") -> Function:
    return PcodeLowerer(context, function).lower(statements, name=name)


# ---------------------------------------------------------------------------
# Verification and printing
# ---------------------------------------------------------------------------

def verify_module(module: Module) -> None:
    defined = {v.id for fn in module.functions for v in fn.params}
    for fn in module.functions:
        if not fn.blocks:
            raise ValueError(f"function {fn.name!r} has no basic blocks")
        for bb in fn.blocks:
            if bb.terminator is None:
                raise ValueError(f"basic block {fn.name}:{bb.name} has no terminator")
            for ins in bb.instructions:
                if ins.result:
                    if ins.result.id in defined:
                        raise ValueError(f"SSA value %{ins.result.id} defined twice")
                    defined.add(ins.result.id)
                for operand in ins.operands:
                    if isinstance(operand, Value) and operand.id not in defined:
                        raise ValueError(f"use of undefined SSA value {operand}")
            for operand in bb.terminator.operands:
                if isinstance(operand, Value) and operand.id not in defined:
                    raise ValueError(f"use of undefined SSA value {operand}")


def _format_operand(value: Any) -> str:
    if isinstance(value, Value):
        return str(value)
    if isinstance(value, BasicBlock):
        return value.name
    if isinstance(value, Register):
        return f"@{value.name}"
    if isinstance(value, Varnode):
        return str(value)
    if isinstance(value, AddressSpace):
        return value.name
    return str(value)


def print_module(module: Module) -> str:
    out = [f'module "{module.name}" {{']
    for fn in module.functions:
        params = ", ".join(f"{v}: {v.type}" for v in fn.params)
        result = f" -> {fn.result_type}" if fn.result_type else ""
        out.append(f"  fn @{fn.name}({params}){result} {{")
        for bb in fn.blocks:
            out.append(f"  {bb.name}:")
            out.extend(f"    {ins}" for ins in bb.instructions)
            if bb.terminator:
                out.append(f"    {bb.terminator}")
        out.append("  }")
    out.append("}")
    return "\n".join(out)


# ---------------------------------------------------------------------------
# Textual syntax (SLY)
# ---------------------------------------------------------------------------

class IRLexer(Lexer):
    # Only syntax words which cannot be IR opcodes are reserved.  Operations
    # deliberately remain IDENTs so adding a new Opcode does not require a
    # lexer edit.
    tokens = {MODULE, FN, TYPE, IDENT, NUMBER, AT, PERCENT, COLON, COMMA,
              LPAREN, RPAREN, LBRACE, RBRACE, ARROW, EQUAL, SEMI}
    ignore = " \t\r"
    ignore_comment = r"//[^\n]*"
    MODULE = r"module"
    FN = r"fn"
    TYPE = r"[uf][0-9]+|bool|void"
    IDENT = r"[A-Za-z_.$][A-Za-z0-9_.$]*"
    NUMBER = r"0[xX][0-9A-Fa-f]+|[0-9]+"
    AT = r"@"
    PERCENT = r"%"
    COLON = r":"
    COMMA = r","
    LPAREN = r"\("
    RPAREN = r"\)"
    LBRACE = r"\{"
    RBRACE = r"\}"
    ARROW = r"->"
    EQUAL = r"="
    SEMI = r";"

    @_(r"\n+")
    def newline(self, t):
        self.lineno += t.value.count("\n")


class IRParse(Parser):
    """SLY parser for the compact textual IR syntax.

    The parser builds the same IR objects as the programmatic API.  Keeping
    semantic construction here deliberately small means transformations can
    never depend on whether the module came from source text or Python.
    """
    tokens = IRLexer.tokens

    def __init__(self, *, context: IRContext | None = None):
        self.context = context or IRContext()
        self.module_obj: Module | None = None
        self.current_fn: Function | None = None
        self.current_bb: BasicBlock | None = None
        self.values: dict[int, Value] = {}
        self._pending_result: int | None = None

    @_('MODULE IDENT LBRACE functions RBRACE')
    def module(self, p):
        module = self.context.new_module(p.IDENT)
        for fn in p.functions:
            fn.module = module
            if fn.blocks:
                for bb in fn.blocks:
                    bb.function = fn
            module.functions.append(fn)
        self.module_obj = module
        module.verify()
        return module

    @_('functions function')
    def functions(self, p):
        return p.functions + [p.function]

    @_('')
    def functions(self, p):
        return []

    @_('FN AT IDENT LPAREN params RPAREN return_type LBRACE blocks RBRACE')
    def function(self, p):
        # Function construction happens after parsing the body so that the
        # parser remains a normal SLY shift/reduce parser while the builder
        # remains the semantic source of truth.
        fn = Function(p.IDENT, None, result_type=p.return_type)
        fn.params = list(p.params)
        fn.blocks = list(p.blocks)
        for bb in fn.blocks:
            bb.function = fn
        return fn

    @_('ARROW TYPE')
    def return_type(self, p):
        return self._type_from_token(p.TYPE)

    @_('')
    def return_type(self, p):
        return None

    @_('params COMMA param')
    def params(self, p):
        return p.params + [p.param]

    @_('param')
    def params(self, p):
        return [p.param]

    @_('')
    def params(self, p):
        return []

    @_('PERCENT NUMBER COLON TYPE')
    def param(self, p):
        return Value(int(p.NUMBER), self._type_from_token(p.TYPE), f"arg{p.NUMBER}")

    @_('blocks block')
    def blocks(self, p):
        return p.blocks + [p.block]

    @_('block')
    def blocks(self, p):
        return [p.block]

    @_('')
    def blocks(self, p):
        return []

    @_('IDENT COLON instructions')
    def block(self, p):
        # A temporary function is used while reducing instructions. It is
        # replaced with the real function in function().
        fn = Function("<parse>", Module("<parse>", self.context))
        bb = BasicBlock(p.IDENT, fn)
        bb.instructions = [item for item in p.instructions if isinstance(item, Instruction)]
        bb.terminator = self._terminator_from_instructions(p.instructions)
        if bb.terminator is None:
            bb.terminate("fallthrough")
        return bb

    @_('instructions instruction')
    def instructions(self, p):
        return p.instructions + [p.instruction]

    @_('')
    def instructions(self, p):
        return []

    @_('PERCENT NUMBER EQUAL IDENT operands SEMI')
    def instruction(self, p):
        rid = int(p.NUMBER)
        op = Opcode(p.IDENT) if p.IDENT in {x.value for x in Opcode} else None
        if op is None:
            raise SyntaxError(f"unknown IR opcode {p.IDENT!r}")
        operands = tuple(p.operands)
        result_type = operands[0].type if operands and isinstance(operands[0], Value) else IRType(64)
        value = Value(rid, result_type)
        self.values[rid] = value
        return Instruction(op, value, operands)

    @_('IDENT operands SEMI')
    def instruction(self, p):
        if p.IDENT == "ret":
            return Terminator("ret", tuple(p.operands))
        if p.IDENT in {"br", "cbr", "fallthrough"}:
            return Terminator(p.IDENT, tuple(p.operands))
        op = Opcode(p.IDENT) if p.IDENT in {x.value for x in Opcode} else None
        if op is None:
            raise SyntaxError(f"unknown IR opcode {p.IDENT!r}")
        return Instruction(op, None, tuple(p.operands))

    @_('operands COMMA operand')
    def operands(self, p):
        return p.operands + [p.operand]

    @_('operand')
    def operands(self, p):
        return [p.operand]

    @_('')
    def operands(self, p):
        return []

    @_('PERCENT NUMBER')
    def operand(self, p):
        rid = int(p.NUMBER)
        if rid in self.values:
            return self.values[rid]
        # Function parameters are also SSA values; create a stable placeholder
        # until their function is assembled.
        value = Value(rid, IRType(64))
        self.values[rid] = value
        return value

    @_('NUMBER')
    def operand(self, p):
        return int(p.NUMBER, 0)

    def _type_from_token(self, text: str) -> IRType:
        if text == "bool":
            return IRType(1, "bool")
        if text == "void":
            return IRType(0, "void")
        return IRType(int(text[1:]))

    @staticmethod
    def _terminator_from_instructions(items):
        for item in reversed(items):
            if isinstance(item, Terminator):
                return item
        return None

    def parse_text(self, text: str) -> Module:
        # SLY's yacc machinery performs the parse; keeping this method as the
        # stable public API also allows future syntax versions without changing
        # callers.
        module = self.parse(iter(IRLexer().tokenize(text)))
        if module is None:
            raise SyntaxError("failed to parse IR")
        return module


# The grammar above intentionally keeps the graph builder as the single source
# of semantic truth. Expose a compact public spelling.
parse_ir = lambda text, *, context=None: IRParse(context=context).parse_text(text)


class IRNodes:
    """Compatibility/convenience constructors for programmatic clients."""
    @staticmethod
    def IntLit(value: int, bits: int = 64) -> tuple[str, int, int]:
        return ("intlit", int(value), int(bits))

    @staticmethod
    def BinaryAdd() -> Opcode:
        return Opcode.ADD


__all__ = [
    "IRType", "SpaceKind", "AddressSpace", "Varnode", "Register", "Value",
    "Opcode", "Instruction", "Terminator", "BasicBlock", "Function", "Module",
    "IRContext", "IRNodes", "PcodeLowerer", "lower_pcode", "verify_module",
    "IRLexer", "IRParse", "parse_ir", "print_module",
]
