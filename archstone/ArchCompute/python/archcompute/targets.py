"""Opt-in architecture simulation through actual ArchML and ArchBE SDKs.

These providers execute architectural semantics on the host. They do not
claim to run code on a physical accelerator or generate hardware.
"""
import ctypes as C
import re
from . import Resource, U32, ADD, SUB, MUL, AND, OR, XOR

OPS = {ADD: "add", SUB: "sub", MUL: "mul", AND: "and", OR: "or", XOR: "xor"}


def _target(spec):
    from archml.api import Target, compile_file
    db = compile_file(spec)
    if db["architecture"] != "RISCV64IM":
        raise ValueError("this adapter currently supports RISCV64IM semantic registers")
    target = Target(db)
    instructions = {op: target.assemble(f"{name} x3, x1, x2") for op, name in OPS.items()}
    for op, (name, args) in instructions.items():
        # Require actual semantics, not just an encoding catalogue.
        target.execute(name, args, [0, 7, 3] + [0] * 29)
    return target, instructions


def add_archml_riscv(engine, spec, id="archml.rv64im"):
    target, instructions = _target(spec)

    def execute(typ, op, a, b):
        if typ != U32:
            raise ValueError("integer architectural profile only")
        instruction = instructions[op]
        return [target.execute(*instruction, [0, x, y] + [0] * 29)[3] & 0xffffffff
                for x, y in zip(a, b)]

    engine.register(Resource(id, "host.cpu", "ArchML RISCV64IM reference semantics",
                             op_mask=sum(1 << op for op in OPS), ns_per_word=50000), execute)


def generate_archbe_rtl(spec, destination):
    """Emit the real ArchBE RTLGen artifacts into a new destination directory."""
    from archbe.sdk import Engine
    _target(spec)
    engine = Engine()
    session = engine.session([str(spec)], options={"oracle": False})
    return engine.write("RTLGen", session, destination)


def add_archbe_rtl(engine, spec, library, prefix, id="archbe.rv64im"):
    """Register a locally generated, explicitly trusted C99 RTL shared library.

    The caller compiles the emitted RTL.c with a C99 compiler. The function
    uses the ArchML source's exact instruction encodings and the generated
    ArchBE step API, not a separately invented evaluator.
    """
    target, instructions = _target(spec)
    if not re.fullmatch(r"rtl_[A-Za-z0-9_]+", prefix):
        raise ValueError("invalid RTL symbol prefix")
    lib = C.CDLL(str(library))
    width = getattr(lib, prefix + "_emu_register_width")
    count = getattr(lib, prefix + "_emu_register_count")
    width.argtypes, width.restype = [], C.c_uint
    count.argtypes, count.restype = [], C.c_size_t
    if width() != 64 or count() != 32:
        raise ValueError("RTL register ABI mismatch")
    step = getattr(lib, prefix + "_emu_step")
    byte = C.c_uint8
    word = C.c_uint64
    step.argtypes = [C.POINTER(byte), C.c_size_t, C.POINTER(word), C.c_size_t]
    step.restype = C.c_int
    code = {}
    for op, inst in instructions.items():
        data = target.encode(*inst)
        code[op] = (byte * len(data)).from_buffer_copy(data)

    def execute(typ, op, a, b):
        if typ != U32:
            raise ValueError("integer architectural profile only")
        insn = code[op]
        out = []
        for x, y in zip(a, b):
            registers = (word * 32)(0, x, y)
            if step(insn, len(insn), registers, 32):
                raise RuntimeError("generated ArchBE RTL rejected instruction")
            out.append(int(registers[3]) & 0xffffffff)
        return out

    engine.register(Resource(id, "host.cpu", "ArchBE generated RISCV64IM C99 semantics",
                             op_mask=sum(1 << op for op in OPS), ns_per_word=5000), execute)
