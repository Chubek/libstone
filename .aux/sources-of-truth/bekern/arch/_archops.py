"""Target-specific operation semantics for the BEKERN architecture kernels.

:func:`domainlet.bekern._engine.execute` implements the algorithms that are
correct for *every* target: liveness, scheduling, section planning, relocation
bookkeeping.  This module adds the knowledge that is only correct for a
particular ISA and that the generic engine cannot infer:

* real fixed-instruction encodings (``nop``/``ret``/barrier forms),
* calling-convention argument classification (integer/float register files,
  AArch64 homogeneous float aggregates, Win64 shadow space, stack overflow),
* vector-length and lane selection for the SIMD families,
* GPU execution-model, workgroup, wave, memory-space, and barrier lowering,
* relocation-record shaping for the object-format kernels.

The single entry point :func:`arch_override` returns ``None`` whenever it has
nothing target-specific to contribute, letting the caller fall through to the
generic engine.  Every result is deterministic and derived only from the
payload and the canonical :mod:`_arch_specs` / ``_binformat_facts`` tables.
"""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from typing import Any

from domainlet.bekern._common import BackendInputError, _align
from domainlet.bekern.arch._arch_specs import arch_stem, get_arch_spec
from domainlet.bekern.arch._binformat_facts import BINFORMAT_SPECS


# ── Fixed instruction encodings ──────────────────────────────────────────────
#
# Only architecturally pinned, operand-free (or canonical-operand) forms are
# listed.  They are byte strings in the byte order the backend emits: little
# endian for AArch64/ARM/AVR/BPF/MIPS/RISC-V/x86, little endian for PowerPC
# (matching the pre-existing engine table), big endian for SPARC, and the
# textual/wasm byte encodings for those targets.
def _b(hex_string: str) -> bytes:
    return bytes.fromhex(hex_string)


FIXED_ENCODINGS: dict[str, dict[str, bytes]] = {
    "aarch64": {
        "nop": _b("1f2003d5"), "ret": _b("c0035fd6"),
        "brk": _b("000020d4"), "brk #0": _b("000020d4"),
        "hlt": _b("000040d4"), "svc": _b("010000d4"), "hvc": _b("020000d4"),
        "wfe": _b("5f2003d5"), "wfi": _b("7f2003d5"), "yield": _b("3f2003d5"),
        "sev": _b("9f2003d5"), "sevl": _b("bf2003d5"),
        "eret": _b("e0039fd6"), "drps": _b("e003bfd6"),
        "bti": _b("1f2403d5"), "bti c": _b("5f2403d5"),
        "bti j": _b("9f2403d5"), "bti jc": _b("df2403d5"),
        "paciasp": _b("3f2303d5"), "autiasp": _b("bf2303d5"),
    },
    "arm32": {
        "nop": _b("00bf"), "bx": _b("7047"), "bx lr": _b("7047"),
        "udf": _b("00de"), "udf #0": _b("00de"),
        "wfe": _b("20bf"), "wfi": _b("30bf"), "yield": _b("10bf"),
        "sev": _b("40bf"), "bkpt": _b("00be"), "bkpt #0": _b("00be"),
    },
    "avr": {
        "nop": _b("0000"), "ret": _b("0895"), "reti": _b("1895"),
        "sleep": _b("8895"), "wdr": _b("a895"), "break": _b("9895"),
        "sei": _b("7894"), "cli": _b("f894"), "sec": _b("0894"),
        "ijmp": _b("0994"), "eijmp": _b("1994"), "rjmp": _b("00c0"),
    },
    "bpf": {
        "exit": _b("9500000000000000"),
        "call": _b("8500000000000000"),
        "ja": _b("0500000000000000"),
        "mov r0, 0": _b("b700000000000000"),
        "mov r0, r1": _b("bf10000000000000"),
    },
    "mips64": {
        "nop": _b("00000000"), "jr": _b("0800e003"), "jr $ra": _b("0800e003"),
        "syscall": _b("0c000000"), "break": _b("0d000000"), "sync": _b("0f000000"),
        "eret": _b("18000042"), "ssnop": _b("40000000"),
    },
    "ppc64": {
        "nop": _b("60000000"), "blr": _b("2000804e"), "bctr": _b("2004804e"),
        "sc": _b("02000044"), "sync": _b("ac04007c"), "isync": _b("2c01004c"),
        "rfi": _b("6400004c"),
    },
    "riscv64": {
        "nop": _b("13000000"), "ret": _b("67800000"),
        "ebreak": _b("73001000"), "ecall": _b("73000000"),
        "fence": _b("0f00f00f"), "fence.i": _b("0f100000"),
        "wfi": _b("73005010"), "mret": _b("73002030"), "sret": _b("73002010"),
        "unimp": _b("00000000"),
    },
    "sparc64": {
        "nop": _b("01000000"), "ret": _b("81c7e008"), "retl": _b("81c3e008"),
        "ta": _b("91d02000"), "ta 0": _b("91d02000"), "flush": _b("81d80000"),
    },
    "wasm": {
        "nop": _b("01"), "unreachable": _b("00"), "return": _b("0f"),
        "end": _b("0b"), "else": _b("05"), "drop": _b("1a"), "select": _b("1b"),
    },
    "spirv": {
        "nop": _b("00000100"), "return": _b("fd000100"),
        "unreachable": _b("ff000100"),
    },
    # LoongArch ``nop`` = ``andi $r0,$r0,0`` (0x03400000); ``ret`` = ``jirl
    # $zero,$ra,0`` (0x4c000020).  Verified against LLVM TableGen.
    "loongarch64": {
        "nop": _b("00004003"), "ret": _b("2000004c"), "jr $ra": _b("2000004c"),
    },
    # AMDGPU SOPP encodings (s_* system ops), little-endian code object words.
    "amdgpu": {
        "nop": _b("000080bf"), "s_nop": _b("000080bf"), "s_endpgm": _b("000081bf"),
        "s_barrier": _b("00008abf"), "s_waitcnt": _b("00008cbf"),
        "s_branch": _b("000082bf"),
    },
    # IBM System z: big-endian 16-bit base ops.  ``nop`` = ``bcr 0,0`` (0x0700),
    # ``br %r14`` = ``bcr 15,%r14`` (0x07fe).  Verified against LLVM TableGen
    # (SystemZ writeNopData emits the 0x07 BCR opcode byte).
    "s390x": {
        "nop": _b("0700"), "br r14": _b("07fe"), "br %r14": _b("07fe"),
        "bcr": _b("0700"), "bc": _b("4700"),
    },
    # Motorola 68000: big-endian 16-bit opcodes.  NOP = 0x4E71, RTS = 0x4E75,
    # RTE = 0x4E73, TRAP #0 = 0x4E40.  Verified against LLVM M68k TableGen.
    "m68k": {
        "nop": _b("4e71"), "rts": _b("4e75"), "rte": _b("4e73"),
        "trap": _b("4e40"), "trap #0": _b("4e40"), "rtr": _b("4e77"),
    },
    # Qualcomm Hexagon: little-endian 32-bit word.  A2_nop = 0x7f000000
    # (Inst{31-16} = 0x7f00, Inst{13-0} = 0).  Verified against LLVM
    # HexagonAsmBackend (Nopcode = 0x7f000000).
    "hexagon": {
        "nop": _b("0000007f"),
    },
}

# The 32-bit MIPS/PowerPC/RISC-V/LoongArch encodings coincide with their
# 64-bit siblings.
FIXED_ENCODINGS["mips32"] = FIXED_ENCODINGS["mips64"]
FIXED_ENCODINGS["ppc32"] = FIXED_ENCODINGS["ppc64"]
FIXED_ENCODINGS["riscv32"] = FIXED_ENCODINGS["riscv64"]
FIXED_ENCODINGS["loongarch32"] = FIXED_ENCODINGS["loongarch64"]


def fixed_encoding(module_name: str, mnemonic: str) -> bytes | None:
    """Return the canonical byte encoding for ``mnemonic`` or ``None``."""
    table = FIXED_ENCODINGS.get(arch_stem(module_name), {})
    key = mnemonic.strip().lower()
    return table.get(key)


# ── Vector length / lane selection ───────────────────────────────────────────

# Native width (bits) of each SIMD family.  Scalable families (SVE/SME/RVV)
# report a width of 0 to signal a runtime-selected vector length.
_FAMILY_WIDTH = {
    "avx512": 512, "avx2": 256, "avx": 256, "fma": 256,
    "sse": 128, "sse4": 128, "simd": 128,
    "neon": 128, "simd128": 128, "vsx": 128, "altivec": 128,
    "msa": 128, "lsx": 128, "lasx": 256, "vis": 64,
    "sve": 0, "sme": 0, "rvv": 0, "crypto": 128,
}
_SCALABLE_FAMILIES = {"sve", "sme", "rvv"}

# Operations whose result genuinely depends on a vector register width.  Ops
# that merely share a vector module (e.g. ``manage_streaming_mode`` in
# ``aarch64_sme``) are deliberately excluded so the generic engine keeps them.
_VL_OPERATIONS = {"choose_vl", "emit_vl", "configure_vtype"}
_VECTOR_LOWERING_OPERATIONS = {
    "lower_sse", "lower_avx", "lower_avx2", "lower_avx512", "lower_gather",
    "lower_permute", "lower_masked", "lower_broadcast", "lower_compress",
    "lower_fma", "lower_sse_fp", "lower_fp16", "lower_bfloat16",
    "lower_aes", "lower_pclmul", "lower_vaes", "lower_sse4",
    "lower_neon", "lower_sme", "lower_sme2", "lower_sve", "lower_rvv",
    "lower_vsx", "lower_msa", "lower_altivec", "lower_vis", "lower_vis2",
    "lower_vis3", "lower_lsx", "lower_lasx", "lower_simd128",
    "lower_relaxed_simd", "lower_v128_lanes", "lower_saturation",
    "lower_crc32",
}

_VECTOR_MODULE_SUFFIXES = tuple(
    sorted(
        {f"_{key}" for key in _FAMILY_WIDTH},
        key=len,
        reverse=True,
    )
)


def _vector_module(module_name: str) -> bool:
    return any(module_name.endswith(suffix) for suffix in _VECTOR_MODULE_SUFFIXES)


def _family_width(module_name: str, arch: str) -> int:
    for suffix in _VECTOR_MODULE_SUFFIXES:
        if module_name.endswith(suffix):
            key = suffix[1:]
            if key in _FAMILY_WIDTH:
                return _FAMILY_WIDTH[key]
    return 128


def _vector_operation(
    kernel: Any,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any],
) -> dict[str, Any] | None:
    module = kernel.name.rsplit(".", 1)[-1]
    arch = arch_stem(kernel.name)
    if operation in _VL_OPERATIONS:
        pass
    elif operation in _VECTOR_LOWERING_OPERATIONS and _vector_module(module):
        pass
    else:
        return None
    family = module.rsplit("_", 1)[-1]
    native = _family_width(module, arch)
    scalable = family in _SCALABLE_FAMILIES
    width = payload.get("vector_width", payload.get("vl", options.get("vector_width")))
    if width is None:
        width = native
    try:
        width = int(width)
    except (TypeError, ValueError) as exc:
        raise BackendInputError(f"{operation}: vector_width must be an integer") from exc
    if width < 0:
        raise BackendInputError(f"{operation}: vector_width must be non-negative")
    element = payload.get("element_width", options.get("element_width", 32))
    try:
        element = int(element)
    except (TypeError, ValueError) as exc:
        raise BackendInputError(f"{operation}: element_width must be an integer") from exc
    if element <= 0:
        raise BackendInputError(f"{operation}: element_width must be positive")
    if width == 0:
        lanes = 0
    else:
        lanes = max(1, width // element)
    if operation in {"choose_vl", "emit_vl", "configure_vtype"}:
        return {
            "vector_length": width,
            "element_width": element,
            "lanes": lanes,
            "scalable": scalable,
            "family": family or arch,
        }
    instructions = payload.get("simd_ops", payload.get("instructions", ()))
    if isinstance(instructions, (str, bytes)) or not isinstance(instructions, Sequence):
        instructions = []
    lowered: list[dict[str, Any]] = []
    for item in instructions:
        entry = dict(item) if isinstance(item, Mapping) else {"opcode": str(item)}
        entry.setdefault("opcode", entry.get("op"))
        lowered.append(entry)
    return {
        "instructions": lowered,
        "vector_width": width or None,
        "element_width": element,
        "lanes": lanes,
        "scalable": scalable,
        "extension": family,
    }


# ── Calling-convention argument classification ───────────────────────────────

_ABI_OPERATIONS = {
    "assign_args", "assign_regs", "assign_regs_rva", "assign_regs_a32",
    "assign_regs_avr", "assign_regs_bpf", "assign_regs_mips", "assign_regs_ppc",
    "assign_regs_sparc", "assign_regs_tc", "assign_regs_la", "assign_regs_spirv",
    "assign_regs_dxil", "assign_regs_amdgpu", "assign_regs_nvptx",
    "assign_regs_s390x", "assign_regs_m68k", "assign_regs_hexagon",
    "classify_arg", "classify_aapcs", "lower_to_sysv",
    "compute_stack_args", "compute_stack_rv",
}

_FLOAT_TYPES = {
    "f16", "f32", "f64", "f80", "f128", "float", "double", "long double",
    "half", "bfloat16", "bf16", "float16", "float32", "float64",
}


def _as_sequence(value: Any) -> list[Any]:
    if isinstance(value, str) or isinstance(value, bytes):
        return []
    if isinstance(value, Sequence):
        return list(value)
    return []


def _type_size(type_name: str, default: int = 8) -> int:
    token = str(type_name).strip().lower().replace(" ", "")
    table = {
        "i8": 1, "u8": 1, "char": 1, "bool": 1,
        "i16": 2, "u16": 2, "short": 2, "f16": 2,
        "i32": 4, "u32": 4, "int": 4, "f32": 4, "float": 4,
        "i64": 8, "u64": 8, "long": 8, "longlong": 8, "f64": 8, "double": 8,
        "ptr": 8, "pointer": 8, "i128": 16, "u128": 16, "f128": 16,
    }
    return table.get(token, default)


def _normalize_arg(arg: Any, index: int) -> dict[str, Any]:
    if isinstance(arg, Mapping):
        type_name = str(arg.get("type", arg.get("kind", "")))
        elements = arg.get("elements")
        element_types = [
            str(e) for e in elements
        ] if isinstance(elements, Sequence) and not isinstance(elements, (str, bytes)) else []
        return {
            "name": str(arg.get("name", arg.get("id", f"arg{index}"))),
            "type": type_name,
            "size": int(arg.get("size", _type_size(type_name))),
            "elements": element_types,
            "is_float": bool(arg.get("float", type_name.lower() in _FLOAT_TYPES)),
            "hfa": int(arg.get("hfa", 0)) if arg.get("hfa") is not None else 0,
        }
    return {
        "name": str(arg),
        "type": "",
        "size": 8,
        "elements": [],
        "is_float": False,
        "hfa": 0,
    }


def _homogeneous_float_count(arg: Mapping[str, Any], arch: str) -> int:
    if arch != "aarch64":
        return int(arg.get("hfa", 0))
    explicit = int(arg.get("hfa", 0))
    if explicit:
        return explicit
    elements = arg.get("elements", [])
    if elements and all(element.lower() in _FLOAT_TYPES for element in elements):
        if 1 < len(elements) <= 4 and len(set(elements)) == 1:
            return len(elements)
    return 0


def _classify_arguments(kernel: Any, payload: Mapping[str, Any]) -> dict[str, Any]:
    spec = getattr(kernel, "architecture", None) or {}
    if not spec:
        try:
            spec = get_arch_spec(arch_stem(kernel.name))
        except KeyError:
            spec = {}
    abi = spec.get("abi", {}) if isinstance(spec.get("abi"), Mapping) else {}
    arch = arch_stem(kernel.name)
    integer_regs = _as_sequence(abi.get("args"))
    float_regs = (
        _as_sequence(payload.get("float_registers"))
        or _as_sequence(abi.get("vector_args"))
        or _as_sequence(abi.get("fpr_args"))
    )
    slot = max(spec.get("word_bits", 64) // 8, 4) or 8
    stack_align = int(abi.get("stack_alignment", slot) or slot)
    convention = str(payload.get("convention", abi.get("name", "")))
    is_win64 = arch in {"amd64", "aarch64"} and "win" in convention.lower() and "64" in convention.lower()
    shadow = int(abi.get("shadow_space", 32 if is_win64 else 0) or 0)
    if is_win64 and arch == "amd64":
        integer_regs = ["rcx", "rdx", "r8", "r9"]
        float_regs = [f"xmm{index}" for index in range(4)]

    raw_args = _as_sequence(payload.get("args")) or _as_sequence(payload.get("arguments"))
    args = [_normalize_arg(arg, index) for index, arg in enumerate(raw_args)]

    locations: dict[str, Any] = {}
    classification: list[dict[str, Any]] = []
    int_index = float_index = 0
    stack_bytes = shadow
    for arg in args:
        name, size = arg["name"], max(int(arg["size"]), 1)
        hfa = _homogeneous_float_count(arg, arch)
        kind = "float" if arg["is_float"] else "integer"
        register: Any = None
        if kind == "float" and float_regs:
            if hfa >= 2 and float_index + hfa <= len(float_regs):
                register = float_regs[float_index:float_index + hfa]
                float_index += hfa
            elif float_index < len(float_regs):
                register = float_regs[float_index]
                float_index += 1
        elif kind == "integer" and int_index < len(integer_regs):
            register = integer_regs[int_index]
            int_index += 1
        record = {"name": name, "kind": kind, "size": size, "type": arg["type"]}
        if hfa >= 2:
            record["hfa"] = hfa
        if register is not None:
            record["location"] = register
            if isinstance(register, list):
                locations[name] = {"registers": [str(item) for item in register], "kind": "hfa"}
            else:
                locations[name] = str(register)
        else:
            step = _align(size, min(max(size, slot), max(stack_align, slot)))
            record["location"] = {"stack_offset": stack_bytes, "size": size}
            locations[name] = {"stack_offset": stack_bytes, "size": size}
            stack_bytes += step
        classification.append(record)
    return {
        "locations": locations,
        "classification": classification,
        "convention": convention,
        "integer_registers_used": min(int_index, len(integer_regs)),
        "float_registers_used": min(float_index, len(float_regs)),
        "registers_used": min(int_index, len(integer_regs)),
        "stack_args": sum(1 for record in classification if isinstance(record["location"], Mapping)),
        "stack_size": _align(stack_bytes, stack_align),
        "stack_alignment": stack_align,
        "shadow_space": shadow,
    }


def _abi_operation(
    kernel: Any,
    operation: str,
    payload: Mapping[str, Any],
) -> dict[str, Any] | None:
    if operation not in _ABI_OPERATIONS:
        return None
    if operation in {"compute_stack_args", "compute_stack_rv"}:
        classified = _classify_arguments(kernel, payload)
        offsets = [
            record["location"]["stack_offset"]
            for record in classified["classification"]
            if isinstance(record["location"], Mapping)
        ]
        return {
            "offsets": offsets,
            "size": classified["stack_size"],
            "alignment": classified["stack_alignment"],
        }
    return _classify_arguments(kernel, payload)


# ── GPU / compute lowering ───────────────────────────────────────────────────

_COMPUTE_OPERATIONS = {
    "lower_spirv", "lower_workgroup", "lower_subgroup", "manage_descriptor_sets",
    "lower_dxil", "lower_wave_ops", "lower_resource_ops", "manage_resource_bindings",
    "lower_nvptx", "lower_lane_ops", "lower_global_memory", "manage_thread_blocks",
    "lower_amdgpu", "lower_tensor_ops", "lower_memory_space", "manage_wavefronts",
    "manage_workgroup_layout", "map_execution_model", "map_shader_stage",
    "map_kernel_metadata", "map_launch_bounds", "manage_shared_memory",
    "lower_barrier", "lower_compute",
}

_WAVE_SIZE = {"amdgpu": 64, "nvptx": 32, "directx": 32, "spirv": 32}
_MAX_WORKGROUP = {"amdgpu": 1024, "nvptx": 1024, "directx": 1024, "spirv": 128, "amd64": 1024}
_MAX_SHARED = {"amdgpu": 65536, "nvptx": 49152, "directx": 32768, "spirv": 32768}
_MEMORY_SPACES = {
    "amdgpu": {"global": "addrspace(1)", "shared": "LDS/addrspace(3)",
               "private": "addrspace(5)", "constant": "addrspace(4)", "flat": "flat"},
    "nvptx": {"global": ".global", "shared": ".shared", "local": ".local",
              "private": ".local", "constant": ".const"},
    "spirv": {"global": "StorageBuffer/Uniform", "shared": "Workgroup",
              "private": "Function", "constant": "UniformConstant"},
    "directx": {"global": "UAV/SRV", "shared": "groupshared",
                "private": "local", "constant": "cbuffer"},
}
_EXECUTION_MODEL = {
    "amdgpu": {"kernel": "AMDGPU_HSA_Kernel", "device": "AMDGPU_Device"},
    "nvptx": {"kernel": "PTX .entry", "device": "PTX .func"},
    "spirv": {"kernel": "Kernel", "glcompute": "GLCompute",
              "vertex": "Vertex", "fragment": "Fragment", "compute": "GLCompute"},
    "directx": {"cs": "Compute", "vs": "Vertex", "ps": "Pixel", "lib": "Library",
                "ms": "Mesh", "as": "Amplification", "gs": "Geometry", "hs": "Hull", "ds": "Domain"},
}
_BARRIER_SCOPES = {
    "amdgpu": ["workgroup", "device", "system"],
    "nvptx": ["block", "device", "system"],
    "directx": ["group", "device"],
    "spirv": ["Workgroup", "Device", "Subgroup"],
}


def _dims(payload: Mapping[str, Any]) -> list[int]:
    for key in ("workgroup", "workgroup_size", "block_size", "local_size", "threads"):
        value = payload.get(key)
        if isinstance(value, Sequence) and not isinstance(value, (str, bytes)):
            dims = [int(item) for item in value]
        elif isinstance(value, int):
            dims = [value]
        else:
            continue
        if dims:
            return [max(1, dim) for dim in dims]
    return [1]


def _compute_operation(
    kernel: Any,
    operation: str,
    payload: Mapping[str, Any],
) -> dict[str, Any] | None:
    if operation not in _COMPUTE_OPERATIONS:
        return None
    arch = arch_stem(kernel.name)
    wave = int(payload.get("wave_size", _WAVE_SIZE.get(arch, 32)) or 32)
    if wave <= 0 or wave & (wave - 1):
        raise BackendInputError(f"{operation}: wave_size must be a positive power of two")
    dims = _dims(payload)
    total = 1
    for dim in dims:
        total *= dim
    max_workgroup = int(payload.get("max_workgroup_size", _MAX_WORKGROUP.get(arch, 1024)))
    shared_bytes = int(payload.get("shared_memory_bytes", payload.get("groupshared_bytes", 0)) or 0)
    max_shared = int(_MAX_SHARED.get(arch, 32768))
    spaces = _MEMORY_SPACES.get(arch, {})
    execution = _EXECUTION_MODEL.get(arch, {})

    base = {
        "architecture": arch,
        "policy": operation,
        "execution_model": execution.get(
            str(payload.get("stage", payload.get("execution_model", "kernel"))).lower(),
            execution.get("kernel", "kernel"),
        ),
        "workgroup": dims,
        "total_threads": total,
        "max_workgroup_size": max_workgroup,
        "wave_size": wave,
        "waves": (total + wave - 1) // wave,
        "memory_spaces": spaces,
        "barrier_scopes": _BARRIER_SCOPES.get(arch, ["workgroup"]),
        "shared_memory_bytes": shared_bytes,
        "max_shared_memory_bytes": max_shared,
        "valid": total <= max_workgroup and shared_bytes <= max_shared,
    }
    violations: list[dict[str, Any]] = []
    if total > max_workgroup:
        violations.append({"kind": "workgroup-too-large", "total_threads": total, "limit": max_workgroup})
    if shared_bytes > max_shared:
        violations.append({"kind": "shared-memory-exceeded", "bytes": shared_bytes, "limit": max_shared})
    base["violations"] = violations

    if operation in {"map_execution_model", "map_shader_stage"}:
        stage = str(payload.get("stage", payload.get("execution_model", "kernel"))).lower()
        base["stage"] = stage
        base["model"] = execution.get(stage, execution.get("kernel", "kernel"))
    if operation in {"lower_memory_space", "manage_shared_memory", "lower_global_memory"}:
        requested = str(payload.get("space", payload.get("memory_space", "global"))).lower()
        base["space"] = requested
        base["lowered_space"] = spaces.get(requested, spaces.get("global", requested))
    if operation in {"lower_barrier", "manage_wavefronts", "lower_subgroup", "lower_wave_ops", "lower_lane_ops"}:
        scope = str(payload.get("scope", "workgroup")).lower()
        base["barrier_scope"] = scope
        base["subgroup_size"] = int(payload.get("subgroup_size", wave) or wave)
        base["lane_mask_bits"] = base["subgroup_size"]
    if operation in {"lower_tensor_ops"}:
        shape = payload.get("shape", payload.get("tensor_shape", [1, 1]))
        if isinstance(shape, Sequence) and not isinstance(shape, (str, bytes)):
            base["tensor_shape"] = [int(item) for item in shape]
        base["fragment"] = str(payload.get("fragment", "row_major"))
    if operation in {"manage_descriptor_sets", "lower_resource_ops", "manage_resource_bindings"}:
        base["descriptor_sets"] = int(payload.get("descriptor_sets", payload.get("set_count", 1)) or 1)
        base["binding_space"] = str(payload.get("space", "space0"))
    return base


# ── Relocation record shaping ────────────────────────────────────────────────

_BINFORMAT_OPERATIONS = {"encode_relocation", "plan_sections", "map_sections"}


def _relocation_attributes(name: str, arch: str) -> dict[str, Any]:
    text = name.upper()
    if "PCREL" in text or "PC32" in text or "PREL" in text or "REL32" in text or "GOTPC" in text:
        return {"pcrel": True, "bits": 32}
    if "CALL" in text or "JUMP" in text or "BRANCH" in text or "REL24" in text or "WDISP" in text:
        return {"pcrel": True, "bits": 26}
    if "ABS64" in text or text.startswith("R_") and "64" in text:
        return {"pcrel": False, "bits": 64}
    if "HI20" in text or "HI16" in text or "HA" in text:
        return {"pcrel": False, "bits": 16, "half": "high"}
    if "LO12" in text or "LO16" in text or "_LO" in text:
        return {"pcrel": False, "bits": 12, "half": "low"}
    if "32" in text:
        return {"pcrel": False, "bits": 32}
    return {"pcrel": False, "bits": 0}


def _binformat_operation(
    kernel: Any,
    operation: str,
    payload: Mapping[str, Any],
) -> dict[str, Any] | None:
    if operation not in _BINFORMAT_OPERATIONS:
        return None
    arch = arch_stem(kernel.name)
    spec = BINFORMAT_SPECS.get(arch, {})
    if operation == "encode_relocation":
        relocations = _as_sequence(payload.get("relocations", payload.get("jumps", ())))
        encoded = []
        for index, relocation in enumerate(relocations):
            record = dict(relocation) if isinstance(relocation, Mapping) else {"type": str(relocation)}
            attributes = _relocation_attributes(str(record.get("type", record.get("name", ""))), arch)
            record.setdefault("order", index)
            record.update({key: value for key, value in attributes.items() if key not in record})
            encoded.append(record)
        return {"relocations": encoded, "count": len(encoded), "architecture": arch}
    if operation == "plan_sections":
        canonical = list(spec.get("sections", ()))
        requested = _as_sequence(payload.get("sections", ()))
        names = [str(entry.get("name")) if isinstance(entry, Mapping) else str(entry) for entry in requested]
        plan = [{"name": name, "flags": "alloc"} for name in names]
        for name in canonical:
            if name not in names:
                plan.append({"name": name, "flags": "alloc" if name != ".bss" else "alloc+write+nobits"})
        return {
            "sections": plan,
            "count": len(plan),
            "format": spec.get("native_container"),
            "alignment": 1 if spec.get("native_container") == "wasm" else 8,
        }
    if operation == "map_sections":
        entries = _as_sequence(payload.get("section_map", payload.get("sections", ())))
        container = spec.get("native_container")
        mapped = [
            {**dict(entry), "container": container} if isinstance(entry, Mapping)
            else {"name": str(entry), "container": container}
            for entry in entries
        ]
        return {"section_map": mapped, "count": len(mapped)}
    return None


# ── Dispatch ─────────────────────────────────────────────────────────────────

def arch_override(
    kernel: Any,
    operation: str,
    payload: Mapping[str, Any],
    options: Mapping[str, Any] | None = None,
) -> dict[str, Any] | None:
    """Return a target-specific result for ``operation``, or ``None``.

    ``None`` means "no architecture-specific behaviour"; the caller must fall
    back to the generic engine.
    """
    if not str(getattr(kernel, "name", "")).startswith("bekern.arch."):
        return None
    if not isinstance(payload, Mapping):
        raise BackendInputError(f"{operation}: payload must be a mapping")
    options = options or {}

    vector = _vector_operation(kernel, operation, payload, options)
    if vector is not None:
        return vector
    abi = _abi_operation(kernel, operation, payload)
    if abi is not None:
        return abi
    compute = _compute_operation(kernel, operation, payload)
    if compute is not None:
        return compute
    binary = _binformat_operation(kernel, operation, payload)
    if binary is not None:
        return binary
    return None


__all__ = ["FIXED_ENCODINGS", "arch_override", "fixed_encoding"]
