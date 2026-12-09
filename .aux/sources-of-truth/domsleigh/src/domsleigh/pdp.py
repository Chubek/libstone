"""Processor Data-Plane Specs (``.pdps``) and a small p-code VM.

The data plane is the executable side of a SLEIGH processor description:
token fields, constructor patterns, p-code semantics, macros, and declared
user operations.  The VM here intentionally executes the structured p-code
AST subset in :mod:`domsleigh.pcode_ast`; it is a reusable kernel for tests,
examples, and consumers that want lightweight emulation without embedding
Ghidra.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Iterable

from . import pcode_ast as pcode
from .richspec import RichSpec, load_richspec
from .serialize_json import dumps as json_dumps, to_data


@dataclass
class ProcessorDataPlaneSpec:
    name: str
    endian: str = "little"
    alignment: int = 1
    tokens: dict[str, Any] = field(default_factory=dict)
    field_owner: dict[str, str] = field(default_factory=dict)
    attachments: dict[str, list[str]] = field(default_factory=dict)
    macros: dict[str, Any] = field(default_factory=dict)
    pcodeops: list[str] = field(default_factory=list)
    constructors: list[Any] = field(default_factory=list)
    tables: dict[str, list[int]] = field(default_factory=dict)
    sources: list[str] = field(default_factory=list)
    metadata: dict[str, Any] = field(default_factory=dict)

    @classmethod
    def from_richspec(
        cls,
        spec: RichSpec,
        *,
        name: str = "unknown",
        sources: Iterable[str] = (),
        metadata: dict[str, Any] | None = None,
    ) -> "ProcessorDataPlaneSpec":
        ctor_indexes = {id(ctor): i for i, ctor in enumerate(spec.constructors)}
        return cls(
            name=name,
            endian=spec.endian,
            alignment=spec.alignment,
            tokens=dict(spec.tokens),
            field_owner=dict(spec.field_owner),
            attachments={key: list(value) for key, value in spec.attachments.items()},
            macros=dict(spec.macros),
            pcodeops=sorted(spec.pcodeops),
            constructors=list(spec.constructors),
            tables={
                table: [ctor_indexes[id(ctor)] for ctor in ctors if id(ctor) in ctor_indexes]
                for table, ctors in spec.tables.items()
            },
            sources=list(sources),
            metadata=dict(metadata or {}),
        )

    @classmethod
    def from_path(cls, source: str | Path, *, name: str | None = None, **kwargs: Any) -> "ProcessorDataPlaneSpec":
        path = Path(source)
        spec = load_richspec(path, include_paths=kwargs.pop("include_paths", [path.parent]), **kwargs)
        return cls.from_richspec(spec, name=name or path.stem, sources=[str(path)])

    @classmethod
    def from_architecture(cls, architecture: Any, *, richspec: RichSpec | None = None) -> "ProcessorDataPlaneSpec":
        if richspec is None:
            source = _first_sleigh_source(getattr(architecture, "sources", []) or [])
            if source is None:
                raise ValueError("architecture has no .slaspec/.sinc source for PDPS")
            richspec = load_richspec(source, include_paths=[Path(source).parent])
        return cls.from_richspec(
            richspec,
            name=getattr(architecture, "name", None) or "unknown",
            sources=getattr(architecture, "sources", []) or [],
            metadata=getattr(architecture, "metadata", {}) or {},
        )

    def mnemonics(self, *, root_only: bool = True) -> list[str]:
        ctors = self._public_constructors(root_only=root_only)
        return sorted({
            ctor.mnemonic for ctor in ctors
            if getattr(ctor, "mnemonic", None) and _looks_like_mnemonic(ctor.mnemonic)
        })

    def opcode_patterns(self, *, root_only: bool = True) -> list[dict[str, Any]]:
        return [
            {
                "table": getattr(ctor, "table_name", ""),
                "mnemonic": getattr(ctor, "mnemonic", None),
                "pattern": getattr(ctor, "pattern", None),
                "operands": list(getattr(ctor, "display_operands", []) or []),
            }
            for ctor in self._public_constructors(root_only=root_only)
            if not getattr(ctor, "mnemonic", None) or _looks_like_mnemonic(ctor.mnemonic)
        ]

    def _public_constructors(self, *, root_only: bool) -> list[Any]:
        if not root_only:
            return list(self.constructors)
        root = [ctor for ctor in self.constructors if getattr(ctor, "is_root", False)]
        return root or list(self.constructors)

    def to_dict(self) -> dict[str, Any]:
        return to_data(self)

    def dumps(self, *, format: str = "json", **kwargs: Any) -> str:
        fmt = format.lower()
        if fmt in {"json", "pdps"}:
            return json_dumps(self, indent=kwargs.pop("indent", 2), **kwargs)
        if fmt in {"yaml", "yml"}:
            from .serialize_yaml import dumps

            return dumps(self, sort_keys=False, **kwargs)
        raise ValueError(f"unsupported PDPS format: {format}")

    def dump_to_file(self, path: str | Path, *, format: str | None = None, **kwargs: Any) -> Path:
        target = Path(path)
        fmt = format or target.suffix.lstrip(".") or "json"
        target.write_text(self.dumps(format=fmt, **kwargs), encoding="utf-8")
        return target


@dataclass
class MemorySpace:
    name: str
    size: int = 0
    wordsize: int = 1
    data: bytearray = field(default_factory=bytearray)

    def ensure(self, end: int) -> None:
        if end > len(self.data):
            self.data.extend(b"\x00" * (end - len(self.data)))

    def read_int(self, offset: int, size: int, *, endian: str = "little") -> int:
        self.ensure(offset + size)
        return int.from_bytes(self.data[offset:offset + size], endian, signed=False)

    def write_int(self, offset: int, size: int, value: int, *, endian: str = "little") -> None:
        self.ensure(offset + size)
        mask = (1 << (size * 8)) - 1
        self.data[offset:offset + size] = int(value & mask).to_bytes(size, endian, signed=False)


@dataclass
class ProcessorState:
    endian: str = "little"
    registers: dict[str, int] = field(default_factory=dict)
    locals: dict[str, int] = field(default_factory=dict)
    spaces: dict[str, MemorySpace] = field(default_factory=dict)
    pc: int | None = None
    trace: list[str] = field(default_factory=list)

    def space(self, name: str | None = None) -> MemorySpace:
        key = name or "ram"
        return self.spaces.setdefault(key, MemorySpace(key))


class PcodeVM:
    """Execute the p-code AST subset used by DomSLEIGH constructors."""

    def __init__(
        self,
        *,
        state: ProcessorState | None = None,
        userops: dict[str, Callable[..., int | None]] | None = None,
    ):
        self.state = state or ProcessorState()
        self.userops = dict(userops or {})

    def execute(self, statements: Iterable[pcode.Stmt]) -> ProcessorState:
        for stmt in statements:
            self.step(stmt)
        return self.state

    def step(self, stmt: pcode.Stmt) -> None:
        if isinstance(stmt, pcode.LocalDecl):
            self.state.locals.setdefault(stmt.name, 0)
        elif isinstance(stmt, pcode.Assign):
            self._assign(stmt.target, self.eval(stmt.value))
        elif isinstance(stmt, pcode.StoreAssign):
            addr = self.eval(stmt.deref.addr)
            size = stmt.deref.size or 1
            self.state.space(stmt.deref.space).write_int(addr, size, self.eval(stmt.value), endian=self.state.endian)
        elif isinstance(stmt, pcode.ExprStmt):
            self.eval(stmt.expr)
        elif isinstance(stmt, pcode.If):
            if self.eval(stmt.cond):
                self._record_branch(stmt.target)
        elif isinstance(stmt, pcode.Goto):
            self._record_branch(stmt.target)
        elif isinstance(stmt, pcode.CallStmt):
            self._record_branch(stmt.target, prefix="call")
        elif isinstance(stmt, pcode.Return):
            self.state.trace.append("return" if stmt.value is None else f"return {self.eval(stmt.value)}")
        elif isinstance(stmt, pcode.Build):
            self.state.trace.append(f"build {stmt.table}")
        elif isinstance(stmt, pcode.CrossBuild):
            self.state.trace.append(f"crossbuild {self.eval(stmt.varnode)} {stmt.table}")
        elif isinstance(stmt, pcode.Export):
            self.state.locals["$export"] = self.eval(stmt.value)

    def eval(self, expr: pcode.Expr) -> int:
        if isinstance(expr, pcode.IntLit):
            return expr.value
        if isinstance(expr, pcode.Ident):
            if expr.name in self.state.locals:
                return self.state.locals[expr.name]
            return self.state.registers.get(expr.name, 0)
        if isinstance(expr, pcode.Sized):
            return self.eval(expr.expr) & _mask(expr.size)
        if isinstance(expr, pcode.BitRange):
            return (self.eval(expr.expr) >> expr.lsb) & _mask_bits(expr.nbits)
        if isinstance(expr, pcode.UnOp):
            value = self.eval(expr.expr)
            if expr.op in {"-", "f-"}:
                return -value
            if expr.op == "~":
                return ~value
            if expr.op == "!":
                return 0 if value else 1
        if isinstance(expr, pcode.BinOp):
            return self._binop(expr.op, self.eval(expr.lhs), self.eval(expr.rhs))
        if isinstance(expr, pcode.Call):
            args = [self.eval(arg) for arg in expr.args]
            return self._call(expr.name, args)
        if isinstance(expr, pcode.Deref):
            return self.state.space(expr.space).read_int(self.eval(expr.addr), expr.size or 1, endian=self.state.endian)
        if isinstance(expr, pcode.LabelRef):
            return 0
        if isinstance(expr, pcode.Indirect):
            return self.eval(expr.expr)
        raise TypeError(f"unsupported p-code expression: {expr!r}")

    def _assign(self, target: pcode.Expr, value: int) -> None:
        if isinstance(target, pcode.Sized):
            value &= _mask(target.size)
            self._assign(target.expr, value)
            return
        if isinstance(target, pcode.BitRange):
            if not isinstance(target.expr, pcode.Ident):
                raise TypeError("bit-range assignment requires an identifier target")
            name = target.expr.name
            old = self.state.locals.get(name, self.state.registers.get(name, 0))
            mask = _mask_bits(target.nbits) << target.lsb
            value = (old & ~mask) | ((value & _mask_bits(target.nbits)) << target.lsb)
            self._write_name(name, value)
            return
        if isinstance(target, pcode.Ident):
            self._write_name(target.name, value)
            return
        raise TypeError(f"unsupported assignment target: {target!r}")

    def _write_name(self, name: str, value: int) -> None:
        if name in self.state.locals or name.startswith("$"):
            self.state.locals[name] = value
        else:
            self.state.registers[name] = value

    def _call(self, name: str, args: list[int]) -> int:
        if name in self.userops:
            result = self.userops[name](*args)
            return 0 if result is None else int(result)
        if name in {"zext", "sext"}:
            return args[0] if args else 0
        if name == "popcount":
            return int(args[0]).bit_count() if args else 0
        if name == "carry":
            return 1 if len(args) >= 2 and args[0] + args[1] > _mask(8) else 0
        self.state.trace.append(f"userop {name}({', '.join(map(str, args))})")
        return 0

    def _binop(self, op: str, lhs: int, rhs: int) -> int:
        if op in {"+", "f+"}: return lhs + rhs
        if op in {"-", "f-"}: return lhs - rhs
        if op in {"*", "f*"}: return lhs * rhs
        if op in {"/", "s/", "f/"}: return 0 if rhs == 0 else lhs // rhs
        if op in {"%", "s%"}: return 0 if rhs == 0 else lhs % rhs
        if op == "&": return lhs & rhs
        if op == "|": return lhs | rhs
        if op == "^": return lhs ^ rhs
        if op == "<<": return lhs << rhs
        if op in {">>", "s>>"}: return lhs >> rhs
        if op in {"==", "f=="}: return int(lhs == rhs)
        if op in {"!=", "f!="}: return int(lhs != rhs)
        if op in {"<", "s<", "f<"}: return int(lhs < rhs)
        if op in {">", "s>", "f>"}: return int(lhs > rhs)
        if op in {"<=", "s<=", "f<="}: return int(lhs <= rhs)
        if op in {">=", "s>=", "f>="}: return int(lhs >= rhs)
        if op == "&&": return int(bool(lhs) and bool(rhs))
        if op == "||": return int(bool(lhs) or bool(rhs))
        if op == "^^": return int(bool(lhs) ^ bool(rhs))
        raise ValueError(f"unsupported p-code operator: {op}")

    def _record_branch(self, target: pcode.Expr, *, prefix: str = "goto") -> None:
        if isinstance(target, pcode.LabelRef):
            self.state.trace.append(f"{prefix} <{target.name}>")
        elif isinstance(target, pcode.Ident):
            self.state.trace.append(f"{prefix} {target.name}")
        else:
            self.state.trace.append(f"{prefix} {self.eval(target)}")


def _first_sleigh_source(sources: Iterable[str]) -> str | None:
    for source in sources:
        if str(source).lower().endswith((".slaspec", ".sinc")):
            return str(source)
    return None


def _mask(size_bytes: int) -> int:
    return _mask_bits(size_bytes * 8)


def _mask_bits(bits: int) -> int:
    return (1 << bits) - 1 if bits > 0 else 0


def _looks_like_mnemonic(value: str) -> bool:
    return bool(value) and (value[0].isalpha() or value[0] in "_.")


ProcessorDataPlane = ProcessorDataPlaneSpec
PDPS = ProcessorDataPlaneSpec

__all__ = [
    "ProcessorDataPlaneSpec", "ProcessorDataPlane", "PDPS",
    "MemorySpace", "ProcessorState", "PcodeVM",
]
