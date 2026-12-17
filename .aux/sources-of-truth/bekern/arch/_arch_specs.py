"""Concrete ISA, register-file, and ABI facts shared by backend kernels.

The architecture kernels are intentionally small discovery units.  Keeping the
target facts here makes their advertisements useful to instruction selection,
register allocation, and ABI lowering without duplicating large tables.
"""

from __future__ import annotations

from collections.abc import Mapping, Sequence
from copy import deepcopy
from typing import Any


def _gpr(prefix: str, count: int) -> list[str]:
    return [f"{prefix}{i}" for i in range(count)]


# Kernel-family suffixes that may follow an architecture key in a module name
# (``bekern.arch.<arch><suffix>``).  Longest matches must come first so that
# ``_avx512``/``_avx2`` are not shadowed by ``_avx``.
ARCH_FAMILY_SUFFIXES: tuple[str, ...] = (
    "_binformat", "_encoding", "_compute", "_thumb2", "_altivec", "_vzeroupper",
    "_bitmanip", "_simd128", "_avx512", "_sse4", "_crypto", "_xmega",
    "_lasx", "_lsx", "_msa", "_vsx", "_neon", "_btf", "_sme", "_rvv",
    "_avx2", "_fma", "_avx", "_simd", "_fp", "_sve", "_vis", "_zba",
    "_zbb", "_zc", "_v2", "_abi",
)


def arch_stem(module_name: str) -> str:
    """Return the architecture key embedded in a bekern kernel module name.

    ``bekern.arch.amd64_avx2`` resolves to ``amd64``; ``bekern.arch.riscv64_rvv``
    resolves to ``riscv64``; an unknown suffix is preserved so callers still
    produce a deterministic (if unrecognised) key.
    """
    stem = module_name.rsplit(".", 1)[-1]
    for suffix in ARCH_FAMILY_SUFFIXES:
        if stem.endswith(suffix) and len(stem) > len(suffix):
            return stem[: -len(suffix)]
    return stem


ARCH_SPECS: dict[str, dict[str, Any]] = {
    "aarch64": {
        "isa": "AArch64 (ARMv8-A A64)",
        "word_bits": 64, "address_bits": 64, "instruction_bits": 32,
        "endianness": "little",
        "registers": {
            "gpr": _gpr("x", 31) + ["sp", "xzr"],
            "simd": _gpr("v", 32), "predicate": _gpr("p", 16),
            "special": ["pc", "nzcv", "fp", "lr"],
        },
        "register_classes": {
            "GPR64": _gpr("x", 31), "GPR32": _gpr("w", 31),
            "FPR128": _gpr("v", 32), "SVE_PRED": _gpr("p", 16),
            "SP": ["sp"], "ZERO": ["xzr"],
        },
        "abi": {"name": "AAPCS64", "args": _gpr("x", 8),
                "returns": ["x0", "x1"], "caller_saved": _gpr("x", 18),
                "callee_saved": [f"x{i}" for i in range(19, 30)],
                "platform_register": "x18", "link_register": "x30",
                "frame_pointer": "x29", "indirect_result": "x8",
                "intra_procedure_scratch": ["x16", "x17"],
                "vector_args": _gpr("v", 8), "vector_returns": ["v0", "v1"],
                "hf_aapcs64": True, "stack_alignment": 16},
        "extensions": [
            "NEON", "AES", "PMULL", "SHA1", "SHA2", "CRC32", "LSE",
            "SVE", "SVE2", "SME", "BTI", "PAC", "MTE", "FP16",
            "DOTPROD", "BF16", "I8MM", "RAS", "SB", "SSBS",
            "FHM", "JSCVT", "FCMA", "RCPC", "TLBI", "MPAM",
        ],
        "encodings": ["data-processing", "load/store", "branch", "system"],
    },
    "amd64": {
        "isa": "AMD64 / x86-64",
        "word_bits": 64, "address_bits": 64, "instruction_bits": "1..15",
        "endianness": "little",
        "registers": {
            "gpr": ["rax","rbx","rcx","rdx","rsi","rdi","rbp","rsp"] + [f"r{i}" for i in range(8, 16)],
            "simd": _gpr("xmm", 32) + _gpr("ymm", 32) + _gpr("zmm", 32),
            "special": ["rip", "rflags", "cs", "ss", "ds", "es", "fs", "gs"],
        },
        "register_classes": {
            "GPR64": ["rax","rbx","rcx","rdx","rsi","rdi","rbp","rsp"] + [f"r{i}" for i in range(8,16)],
            "XMM": _gpr("xmm", 32), "YMM": _gpr("ymm", 32), "ZMM": _gpr("zmm", 32),
            "FLAGS": ["rflags"], "SEGMENT": ["cs","ss","ds","es","fs","gs"],
        },
        "abi": {"name": "SysV AMD64", "args": ["rdi","rsi","rdx","rcx","r8","r9"],
                "returns": ["rax","rdx"], "caller_saved": ["rax","rcx","rdx","rsi","rdi","r8","r9","r10","r11"],
                "callee_saved": ["rbx","rsp","rbp","r12","r13","r14","r15"],
                "varargs_registers": ["al"], "vector_args": _gpr("xmm", 8),
                "vector_returns": ["xmm0", "xmm1"],
                "red_zone": 128, "stack_alignment": 16,
                "win32_vector_args": _gpr("xmm", 4)},
        "extensions": [
            "MMX", "SSE", "SSE2", "SSE3", "SSSE3", "SSE4.1", "SSE4.2",
            "AVX", "AVX2", "AVX-512", "FMA", "BMI1", "BMI2", "AES",
            "PCLMULQDQ", "POPCNT", "MOVBE", "LZCNT", "RDRAND", "RDSEED",
            "ADX", "SHA", "GFNI", "VAES", "VPCLMULQDQ", "F16C", "XOP",
            "FMA4", "SSE4A", "AMX", "KEYLOCKER", "CET",
        ],
        "encodings": ["legacy", "REX", "VEX", "EVEX", "ModR/M", "SIB"],
    },
    "x86": {
        "isa": "IA-32 / x86",
        "word_bits": 32, "address_bits": 32, "instruction_bits": "1..15",
        "endianness": "little",
        "registers": {
            "gpr": ["eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp"],
            "mmx": _gpr("mm", 8),
            "simd": _gpr("xmm", 32) + _gpr("ymm", 32) + _gpr("zmm", 32),
            "x87": _gpr("st", 8),
            "special": ["eip", "eflags", "cs", "ss", "ds", "es", "fs", "gs"],
        },
        "register_classes": {
            "GPR32": ["eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp"],
            "MMX": _gpr("mm", 8), "XMM": _gpr("xmm", 32), "YMM": _gpr("ymm", 32),
            "ZMM": _gpr("zmm", 32), "X87": _gpr("st", 8), "FLAGS": ["eflags"],
            "SEGMENT": ["cs", "ss", "ds", "es", "fs", "gs"],
        },
        "abi": {"name": "cdecl / SysV i386", "args": [], "returns": ["eax", "edx"],
                "caller_saved": ["eax", "ecx", "edx"], "callee_saved": ["ebx", "esi", "edi", "ebp"],
                "stack_alignment": 16, "regparm_variants": [0, 3],
                "stdcall_callee_pops": True, "fastcall_regs": ["ecx", "edx"]},
        "extensions": [
            "16-bit", "32-bit", "real mode", "protected mode", "MMX", "SSE",
            "SSE2", "SSE3", "SSSE3", "SSE4.1", "SSE4.2", "AVX", "AVX2",
            "AVX-512", "FMA", "BMI1", "BMI2", "AES", "PCLMULQDQ", "POPCNT",
            "MOVBE", "LZCNT", "RDRAND", "RDSEED", "ADX", "SHA", "GFNI",
            "VAES", "VPCLMULQDQ",
        ],
        "encodings": ["legacy", "prefix", "ModR/M", "SIB"],
    },
    "arm32": {
        "isa": "ARMv7-A AArch32",
        "word_bits": 32, "address_bits": 32, "instruction_bits": [16, 32],
        "endianness": "bi-endian",
        "registers": {"gpr": _gpr("r", 16), "special": ["sp","lr","pc","cpsr","apsr"],
                      "vfp_single": _gpr("s", 32), "vfp_double": _gpr("d", 32),
                      "neon_quad": _gpr("q", 16)},
        "register_classes": {"GPR": _gpr("r", 16), "ARG": ["r0","r1","r2","r3"],
                             "VFP": _gpr("s", 32) + _gpr("d", 16),
                             "NEON_D": _gpr("d", 32), "NEON_Q": _gpr("q", 16),
                             "CORE_SP": ["sp"], "CORE_LR": ["lr"], "CORE_PC": ["pc"]},
        "abi": {"name": "AAPCS32", "args": ["r0","r1","r2","r3"], "returns": ["r0","r1"],
                "caller_saved": ["r0","r1","r2","r3","r12"],
                "callee_saved": ["r4","r5","r6","r7","r8","r10","r11"],
                "platform_register": "r9", "intra_procedure": "r12",
                "stack_pointer": "sp", "link_register": "lr", "frame_pointer": "r11",
                "vfp_args": ["d0","d1","d2","d3","d4","d5","d6","d7"],
                "vfp_returns": ["d0","d1"], "hf_aapcs32": True, "stack_alignment": 8},
        "extensions": [
            "ARMv4T", "ARMv5TE", "ARMv6", "ARMv6-M", "ARMv7", "ARMv8",
            "Thumb", "Thumb-2", "VFPv2", "VFPv3", "VFPv4",
            "NEON", "TrustZone", "DSP", "Virtualization", "Cortex-A", "Cortex-R", "Cortex-M",
        ],
        "encodings": ["ARM32", "Thumb16", "Thumb32", "IT"],
    },
    "avr": {
        "isa": "AVR 8-bit",
        "word_bits": 8, "address_bits": 16, "instruction_bits": [16, 32],
        "endianness": "little",
        "registers": {"gpr": _gpr("r", 32), "special": ["sreg","sp","pc"],
                      "pointer": ["x", "y", "z"]},
        "register_classes": {"GPR8": _gpr("r", 32), "PTR16": ["x","y","z"],
                             "CALL_CLOBBERED": ["r18","r19","r20","r21","r22","r23","r24","r25","r26","r27","r30","r31"]},
        "abi": {"name": "AVR-GCC", "args": ["r25","r24","r23","r22","r21","r20","r19","r18"],
                "returns": ["r24","r25"], "zero_register": "r1",
                "argument_registers": ["r25:r24","r23:r22","r21:r20","r19:r18"],
                "call_clobbers": ["r18","r19","r20","r21","r22","r23","r24","r25","r26","r27","r30","r31"],
                "stack_alignment": 1},
        "extensions": ["classic", "enhanced", "tiny", "XMEGA", "LPM", "ELPM", "RAMPZ", "EIND",
                       "MOVW", "LPM-Z", "DES", "CRC", "XMega-RMW"],
        "encodings": ["16-bit", "32-bit LDS/STS/JMP/CALL"],
    },
    "bpf": {
        "isa": "eBPF ISA",
        "word_bits": 64, "address_bits": 64, "instruction_bits": 64,
        "endianness": "target", "registers": {"gpr": _gpr("r", 11)},
        "register_classes": {"BPF_GPR": _gpr("r", 10), "FRAME": ["r10"]},
        "abi": {"name": "eBPF helper ABI", "args": ["r1","r2","r3","r4","r5"],
                "returns": ["r0"], "callee_saved": ["r6","r7","r8","r9"],
                "frame_pointer": "r10", "stack_size": 512, "stack_alignment": 8},
        "extensions": ["BPF-to-BPF calls", "maps", "helpers", "tail calls", "BTF", "CO-RE", "kfuncs",
                       "atomics", "bounded-loops", "global-data", "probe-read-kernel"],
        "encodings": ["8-byte", "LDDW (16-byte wide load)"],
    },
    "mips64": {
        "isa": "MIPS64 (MIPS III/IV/V/Release 6)",
        "word_bits": 64, "address_bits": 64, "instruction_bits": 32,
        "endianness": "bi-endian",
        "registers": {"gpr": [f"${i}" for i in range(32)], "fpr": _gpr("f", 32),
                      "special": ["hi","lo","pc"]},
        "register_aliases": {
            "$zero": "$0", "$at": "$1", "$v0": "$2", "$v1": "$3",
            **{f"$a{i}": f"${i + 4}" for i in range(8)},
            "$t0": "$8", "$t1": "$9", "$t2": "$10", "$t3": "$11",
            "$t4": "$12", "$t5": "$13", "$t6": "$14", "$t7": "$15",
            **{f"$s{i}": f"${i + 16}" for i in range(8)},
            "$t8": "$24", "$t9": "$25", "$k0": "$26", "$k1": "$27",
            "$gp": "$28", "$sp": "$29", "$fp": "$30", "$s8": "$30", "$ra": "$31",
        },
        "register_classes": {"GPR": [f"${i}" for i in range(32)], "FPR": _gpr("f", 32),
                             "HI_LO": ["hi","lo"]},
        "abi": {"name": "o64/n32", "args": ["$a0","$a1","$a2","$a3","$a4","$a5","$a6","$a7"],
                "returns": ["$v0","$v1"], "callee_saved": [f"${i}" for i in range(16,24)] + ["$gp","$sp","$fp"],
                "fpr_args": [f"$f{i}" for i in range(12,20)],
                "fpr_returns": ["$f0", "$f2"], "branch_delay_slot": True,
                "stack_alignment": 16},
        "extensions": ["MIPS16", "microMIPS", "DSP", "DSP-R2", "MSA", "MIPS-3D", "MDMX", "SmartMIPS", "MT", "R6", "nan2008", "VZ", "MCU", "Virt"],
        "encodings": ["R", "I", "J", "microMIPS"],
    },
    "mips32": {
        "isa": "MIPS32 (MIPS32r2/r5)",
        "word_bits": 32, "address_bits": 32, "instruction_bits": 32,
        "endianness": "bi-endian",
        "registers": {"gpr": [f"${i}" for i in range(32)], "fpr": _gpr("f", 32),
                      "special": ["hi","lo","pc"]},
        "register_aliases": {
            "$zero": "$0", "$at": "$1", "$v0": "$2", "$v1": "$3",
            **{f"$a{i}": f"${i + 4}" for i in range(4)},
            **{f"$t{i}": f"${i + 8}" for i in range(8)},
            **{f"$s{i}": f"${i + 16}" for i in range(8)},
            "$t8": "$24", "$t9": "$25", "$k0": "$26", "$k1": "$27",
            "$gp": "$28", "$sp": "$29", "$fp": "$30", "$s8": "$30", "$ra": "$31",
        },
        "register_classes": {"GPR": [f"${i}" for i in range(32)], "FPR": _gpr("f", 32),
                             "HI_LO": ["hi","lo"]},
        "abi": {"name": "o32", "args": ["$a0","$a1","$a2","$a3"], "returns": ["$v0","$v1"],
                "callee_saved": [f"${i}" for i in range(16,24)] + ["$gp","$sp","$fp"],
                "fpr_args": [f"$f{i}" for i in range(12,16)],
                "fpr_returns": ["$f0", "$f2"], "branch_delay_slot": True,
                "stack_alignment": 8},
        "extensions": ["MIPS16", "microMIPS", "DSP", "DSP-R2", "MSA", "MIPS-3D", "MDMX", "SmartMIPS", "MT", "R5", "nan2008", "VZ", "MCU", "Virt"],
        "encodings": ["R", "I", "J", "microMIPS"],
    },
    "ppc64": {
        "isa": "Power ISA 64",
        "word_bits": 64, "address_bits": 64, "instruction_bits": 32,
        "endianness": "bi-endian",
        "registers": {"gpr": _gpr("r", 32), "fpr": _gpr("f", 32), "vector": _gpr("v", 32),
                      "special": ["lr","ctr","cr","xer"]},
        "register_classes": {"GPR": _gpr("r", 32), "FPR": _gpr("f", 32), "VR": _gpr("v", 32),
                             "CR_FIELD": [f"cr{i}" for i in range(8)]},
        "abi": {"name": "ELFv2", "args": [f"r{i}" for i in range(3,11)], "returns": ["r3","r4"],
                "callee_saved": [f"r{i}" for i in range(14,32)] + ["f14-f31"],
                "fpr_args": [f"f{i}" for i in range(1,13)],
                "vector_args": [f"v{i}" for i in range(2,13)],
                "stack_pointer": "r1", "toc": "r2", "stack_alignment": 16,
                "elfv1_struct_args": False},
        "extensions": ["AltiVec/VMX", "VSX", "VLE", "BookE", "SPE", "POWER8", "POWER9", "POWER10", "POWER11"],
        "encodings": ["D", "X", "XL", "XO", "M", "fixed32"],
    },
    "ppc32": {
        "isa": "Power ISA 32",
        "word_bits": 32, "address_bits": 32, "instruction_bits": 32,
        "endianness": "bi-endian",
        "registers": {"gpr": _gpr("r", 32), "fpr": _gpr("f", 32), "vector": _gpr("v", 32),
                      "special": ["lr", "ctr", "cr", "xer"]},
        "register_classes": {"GPR": _gpr("r", 32), "FPR": _gpr("f", 32), "VR": _gpr("v", 32),
                             "CR_FIELD": [f"cr{i}" for i in range(8)]},
        "abi": {"name": "SysV/EABI", "args": [f"r{i}" for i in range(3,11)], "returns": ["r3", "r4"],
                "callee_saved": [f"r{i}" for i in range(14,32)] + ["f14-f31"],
                "fpr_args": [f"f{i}" for i in range(1,9)],
                "stack_pointer": "r1", "toc": "r2", "stack_alignment": 16},
        "extensions": ["AltiVec/VMX", "VSX", "VLE", "BookE", "SPE", "POWER8", "POWER9", "POWER10"],
        "encodings": ["D", "X", "XL", "XO", "M", "fixed32"],
    },
    "riscv64": {
        "isa": "RISC-V RV64G",
        "word_bits": 64, "address_bits": 64, "instruction_bits": [16, 32],
        "endianness": "little",
        "registers": {"gpr": _gpr("x", 32), "fpr": _gpr("f", 32), "vector": _gpr("v", 32)},
        "register_aliases": {
            "zero": "x0", "ra": "x1", "sp": "x2", "gp": "x3", "tp": "x4",
            **{f"t{i}": f"x{i + 5}" for i in range(3)},
            "fp": "x8", "s0": "x8", "s1": "x9",
            **{f"a{i}": f"x{i + 10}" for i in range(8)},
            **{f"s{i}": f"x{i + 16}" for i in range(2, 12)},
            **{f"t{i}": f"x{i + 25}" for i in range(3, 7)},
        },
        "register_classes": {"GPR": _gpr("x", 32), "FPR": _gpr("f", 32), "VR": _gpr("v", 32),
                             "ZERO": ["x0"], "ARG": [f"x{i}" for i in range(10,18)]},
        "abi": {"name": "RISC-V LP64D", "args": [f"x{i}" for i in range(10,18)], "returns": ["x10","x11"],
                "fpr_args": [f"f{i}" for i in range(10,18)], "fpr_returns": ["f10","f11"],
                "fpr_callee_saved": ["f8", "f9"] + [f"f{i}" for i in range(18, 28)],
                "callee_saved": ["x2","x8","x9"] + [f"x{i}" for i in range(18,28)],
                "stack_alignment": 16},
        "extensions": ["I", "M", "A", "F", "D", "C", "V", "B", "Zicsr", "Zifencei", "Zba", "Zbb", "Zbc", "Zbs",
                       "Zfh", "Zicbom", "Zicboz", "Zkt", "Zvbb", "Sv39", "Sv48", "Sv57", "H"],
        "encodings": ["R", "I", "S", "B", "U", "J", "compressed16"],
    },
    "riscv32": {
        "isa": "RISC-V RV32G",
        "word_bits": 32, "address_bits": 32, "instruction_bits": [16, 32],
        "endianness": "little",
        "registers": {"gpr": _gpr("x", 32), "fpr": _gpr("f", 32), "vector": _gpr("v", 32)},
        "register_aliases": {
            "zero": "x0", "ra": "x1", "sp": "x2", "gp": "x3", "tp": "x4",
            **{f"t{i}": f"x{i + 5}" for i in range(3)},
            "fp": "x8", "s0": "x8", "s1": "x9",
            **{f"a{i}": f"x{i + 10}" for i in range(8)},
            **{f"s{i}": f"x{i + 16}" for i in range(2, 12)},
            **{f"t{i}": f"x{i + 25}" for i in range(3, 7)},
        },
        "register_classes": {"GPR": _gpr("x", 32), "FPR": _gpr("f", 32), "VR": _gpr("v", 32),
                             "ZERO": ["x0"], "ARG": [f"x{i}" for i in range(10,18)]},
        "abi": {"name": "RISC-V ILP32D", "args": [f"x{i}" for i in range(10,18)], "returns": ["x10", "x11"],
                "fpr_args": [f"f{i}" for i in range(10,18)], "fpr_returns": ["f10","f11"],
                "fpr_callee_saved": ["f8", "f9"] + [f"f{i}" for i in range(18, 28)],
                "callee_saved": ["x2", "x8", "x9"] + [f"x{i}" for i in range(18, 28)],
                "stack_alignment": 16},
        "extensions": ["I", "M", "A", "F", "D", "C", "V", "B", "Zicsr", "Zifencei", "Zba", "Zbb", "Zbc", "Zbs",
                       "Zfh", "Zicbom", "Zicboz", "Zkt", "Zve32x", "Sv32", "H"],
        "encodings": ["R", "I", "S", "B", "U", "J", "compressed16"],
    },
    "sparc64": {
        "isa": "SPARC V9", "word_bits": 64, "address_bits": 64, "instruction_bits": 32,
        "endianness": "big", "registers": {"gpr": [f"%r{i}" for i in range(32)], "special": ["%pc","%npc","%psr","%y"]},
        "register_aliases": {
            **{f"%g{i}": f"%r{i}" for i in range(8)},
            **{f"%o{i}": f"%r{i + 8}" for i in range(8)},
            **{f"%l{i}": f"%r{i + 16}" for i in range(8)},
            **{f"%i{i}": f"%r{i + 24}" for i in range(8)},
        },
        "register_classes": {"GPR": [f"%r{i}" for i in range(32)], "OUT": [f"%o{i}" for i in range(8)],
                             "LOCAL": [f"%l{i}" for i in range(8)], "IN": [f"%i{i}" for i in range(8)]},
        "abi": {"name": "SPARC V9", "args": [f"%o{i}" for i in range(6)], "returns": ["%o0"],
                "fpr_args": [f"%f{i}" for i in range(0, 32, 2)][:16],
                "windows": True, "delay_slot": True, "register_window_size": 24,
                "leaf_routine_optimization": True, "stack_alignment": 16},
        "extensions": ["VIS", "VIS2", "VIS3", "VIS4", "UltraSPARC", "V9", "POPC", "CAS", "TRAAP"],
        "encodings": ["format1", "format2", "format3", "delayed-CTI"],
    },
    "loongarch64": {
        "isa": "LoongArch64", "word_bits": 64, "address_bits": 64, "instruction_bits": 32,
        "endianness": "little", "registers": {"gpr": [f"$r{i}" for i in range(32)], "fpr": _gpr("f", 32),
                                                "vector": _gpr("v", 32), "special": ["$pc","$ra","$fcc0-$fcc7"]},
        "register_aliases": {
            "$zero": "$r0", "$ra": "$r1", "$tp": "$r2", "$sp": "$r3",
            **{f"$a{i}": f"$r{i + 4}" for i in range(8)},
            **{f"$t{i}": f"$r{i + 12}" for i in range(9)},
            "$fp": "$r22",
            **{f"$s{i}": f"$r{i + 23}" for i in range(9)},
        },
        "register_classes": {"GPR": [f"$r{i}" for i in range(32)], "FPR": _gpr("f", 32), "LSX": _gpr("v", 32),
                             "LASX": _gpr("x", 32), "ARG": [f"$a{i}" for i in range(8)]},
        "abi": {"name": "LoongArch64 psABI", "args": [f"$a{i}" for i in range(8)], "returns": ["$a0","$a1"],
                "fpr_args": [f"$f{i+12}" for i in range(8)],
                "callee_saved": [f"$s{i}" for i in range(9)], "stack_alignment": 16},
        "extensions": ["F32", "F64", "LSX", "LASX", "LBT", "LAM"],
        "encodings": ["fixed32"],
    },
    "loongarch32": {
        "isa": "LoongArch32", "word_bits": 32, "address_bits": 32, "instruction_bits": 32,
        "endianness": "little", "registers": {"gpr": [f"$r{i}" for i in range(32)], "fpr": _gpr("f", 32),
                                                "vector": _gpr("v", 32), "special": ["$pc","$ra","$fcc0-$fcc7"]},
        "register_aliases": {
            "$zero": "$r0", "$ra": "$r1", "$tp": "$r2", "$sp": "$r3",
            **{f"$a{i}": f"$r{i + 4}" for i in range(8)},
            **{f"$t{i}": f"$r{i + 12}" for i in range(9)},
            "$fp": "$r22",
            **{f"$s{i}": f"$r{i + 23}" for i in range(9)},
        },
        "register_classes": {"GPR": [f"$r{i}" for i in range(32)], "FPR": _gpr("f", 32), "LSX": _gpr("v", 32),
                             "LASX": _gpr("x", 32), "ARG": [f"$a{i}" for i in range(8)]},
        "abi": {"name": "LoongArch32 psABI", "args": [f"$a{i}" for i in range(8)], "returns": ["$a0","$a1"],
                "callee_saved": [f"$s{i}" for i in range(9)], "stack_alignment": 16},
        "extensions": ["F32", "F64", "LSX", "LASX", "LBT", "LAM"],
        "encodings": ["fixed32"],
    },
    "tricore": {
        "isa": "Infineon TriCore", "word_bits": 32, "address_bits": 32, "instruction_bits": [16, 32],
        "endianness": "little", "registers": {"data": _gpr("d", 16), "address": _gpr("a", 16), "special": ["pc","psw","pcxi"]},
        "register_classes": {"DATA": _gpr("d", 16), "ADDR": _gpr("a", 16),
                             "PAIR": [f"d{i}:a{i}" for i in range(16)]},
        "abi": {"name": "TriCore EABI", "args": ["d4","d5","d6","d7"], "returns": ["d2"],
                "stack_pointer": "a10", "return_address": "a11",
                "upper_context_aggregate": True, "stack_alignment": 8},
        "extensions": ["bit-reverse", "circular addressing", "PCP", "FPU", "saturation",
                       "SIMD-1", "SIMD-2", "MAV", "HLL"],
        "encodings": ["16-bit", "32-bit"],
    },
    "spirv": {
        "isa": "SPIR-V compute and graphics IR",
        "word_bits": 32, "address_bits": 64, "instruction_bits": "32-bit words",
        "endianness": "little",
        "registers": {
            "ids": ["ssa-id"],
            "value_types": ["void", "bool", "int", "float", "vector", "matrix", "pointer", "image", "sampler"],
            "special": ["builtins", "execution_model", "memory_model"],
        },
        "register_classes": {
            "ID": ["ssa-id"], "PRED": ["bool"], "PTR": ["pointer"],
            "COMPOSITE": ["vector", "matrix"], "RESOURCE": ["image", "sampler"],
        },
        "abi": {"name": "SPIR-V logical layout", "args": "OpFunctionParameter ids",
                "returns": "OpReturnValue id", "memory_model": ["Logical GLSL450", "VulkanKHR"],
                "entry_points": ["GLCompute", "Kernel"], "stack_alignment": 4,
                "workgroup_builtin": "WorkgroupId", "subgroup_builtin": "SubgroupId"},
        "extensions": [
            "Shader", "Kernel", "Addresses", "Linkage", "Int8", "Int16", "Int64",
            "Float16", "Float64", "Vector16", "VariablePointers", "GroupNonUniform",
            "CooperativeMatrixKHR", "RayTracingKHR", "VulkanMemoryModelKHR",
        ],
        "encodings": ["magic+version+generator+bound+schema", "word-count/opcode", "literal strings", "ids"],
    },
    "directx": {
        "isa": "DirectX DXIL/DXBC shader IR",
        "word_bits": 32, "address_bits": 64, "instruction_bits": "LLVM bitcode records",
        "endianness": "little",
        "registers": {
            "virtual": ["value"],
            "resource": ["cbv", "srv", "uav", "sampler"],
            "system": ["thread_id", "group_id", "lane_id", "wave_mask"],
            "value_types": ["i1", "i16", "i32", "i64", "f16", "f32", "f64", "vector"],
        },
        "register_classes": {
            "VALUE": ["value"], "PRED": ["i1"], "RESOURCE": ["cbv", "srv", "uav", "sampler"],
            "WAVE": ["lane_id", "wave_mask"],
        },
        "abi": {"name": "DXIL shader signature", "args": "semantic/register-bound inputs",
                "returns": "semantic/register-bound outputs", "entry_points": ["cs", "vs", "ps", "lib"],
                "stack_alignment": 4, "resource_spaces": ["space0", "spaceN"],
                "thread_id_builtin": "SV_DispatchThreadID", "group_id_builtin": "SV_GroupID"},
        "extensions": [
            "Shader Model 6", "wave-ops", "16-bit types", "typed UAV loads",
            "raytracing", "mesh shaders", "amplification shaders", "work graphs",
            "native low precision", "DXR", "DXIL library",
        ],
        "encodings": ["DXBC container", "DXIL bitcode", "shader signatures", "root-signature metadata"],
    },
    "amdgpu": {
        "isa": "AMD GCN/RDNA GPU ISA",
        "word_bits": 32, "address_bits": 64, "instruction_bits": [32, 64],
        "endianness": "little",
        "registers": {
            "sgpr": _gpr("sgpr", 106),
            "vgpr": _gpr("vgpr", 256),
            "agpr": _gpr("agpr", 256),
            "special": ["exec", "vcc", "scc", "m0", "flat_scratch", "xnack_mask", "lds_direct"],
        },
        "register_classes": {
            "SGPR_32": _gpr("sgpr", 106), "SGPR_64": [f"sgpr{i}:sgpr{i + 1}" for i in range(0, 106, 2)],
            "VGPR_32": _gpr("vgpr", 256), "AGPR_32": _gpr("agpr", 256),
            "EXEC": ["exec"], "VCC": ["vcc"], "LDS": ["lds_direct"],
        },
        "abi": {"name": "AMDGPU HSA kernel ABI", "args": _gpr("sgpr", 16),
                "returns": [], "caller_saved": _gpr("vgpr", 256), "callee_saved": [],
                "kernel_descriptor": ".rodata kernel descriptor", "workitem_id": ["vgpr0", "vgpr1", "vgpr2"],
                "queue_ptr": "sgpr0:sgpr1", "kernarg_segment_ptr": "sgpr4:sgpr5",
                "stack_alignment": 16, "wavefront_size": [32, 64]},
        "extensions": [
            "GCN", "RDNA", "CDNA", "wave32", "wave64", "flat-addressing",
            "DS/LDS", "buffer ops", "image ops", "MFMA", "WMMA", "XNACK",
            "SRAMECC", "s_waitcnt", "amdhsa metadata",
        ],
        "encodings": ["SOP1", "SOP2", "SOPK", "VOP1", "VOP2", "VOP3", "SMEM", "MUBUF", "DS", "FLAT"],
    },
    "nvptx": {
        "isa": "NVIDIA PTX virtual GPU ISA",
        "word_bits": 32, "address_bits": 64, "instruction_bits": "textual PTX directives",
        "endianness": "little",
        "registers": {
            "virtual": ["b", "u16", "u32", "u64", "f16", "f32", "f64", "pred"],
            "predicate": _gpr("p", 8),
            "special": ["tid", "ntid", "ctaid", "nctaid", "warpid", "laneid", "clock"],
        },
        "register_classes": {
            "PRED": _gpr("p", 8), "B32": ["u32", "f32"], "B64": ["u64", "f64"],
            "VECTOR": ["v2", "v4"], "SPECIAL": ["tid", "ctaid", "laneid"],
        },
        "abi": {"name": "NVPTX kernel parameter ABI", "args": "param address space",
                "returns": "return param space", "caller_saved": _gpr("p", 8),
                "callee_saved": [], "stack_alignment": 16, "warp_size": 32,
                "thread_id_builtin": "%tid", "block_id_builtin": "%ctaid"},
        "extensions": [
            "sm_50", "sm_70", "sm_80", "sm_90", "bar.sync", "vote", "shfl",
            "wmma", "mma", "cp.async", "global/shared/local/const spaces",
            "texture/surface", "cluster", "tensor-map",
        ],
        "encodings": ["PTX text", "directives", "state spaces", "SASS via ptxas"],
    },
    "wasm": {
        "isa": "WebAssembly 1.0 + reference/SIMD extensions", "word_bits": 32, "address_bits": 32,
        "instruction_bits": "variable", "endianness": "little",
        "registers": {"value_types": ["i32","i64","f32","f64","v128","funcref","externref"], "locals": "unbounded"},
        "register_classes": {"I32": ["local"], "I64": ["local"], "F32": ["local"], "F64": ["local"], "V128": ["local"]},
        "abi": {"name": "Wasm stack/value ABI", "args": "typed stack", "returns": "typed stack",
                "multivalue": True, "stack_alignment": 16, "canonicalize_nan": True},
        "extensions": [
            "bulk-memory", "reference-types", "SIMD", "relaxed-simd", "threads",
            "tail-call", "multi-value", "exception-handling", "memory64",
            "extended-const", "sign-extension", "GC", "multi-memory",
            "half-precision", "custom-page-sizes", "imported-strings",
        ],
        "encodings": ["LEB128", "sections", "structured-control"],
    },
    "s390x": {
        "isa": "IBM System z (z/Architecture)",
        "word_bits": 64, "address_bits": 64, "instruction_bits": [16, 32, 48],
        "endianness": "big",
        "registers": {
            "gpr": _gpr("r", 16), "fpr": _gpr("f", 16),
            "access": _gpr("a", 16), "vector": _gpr("v", 32),
            "special": ["pc", "cc", "fpc"],
        },
        "register_classes": {
            "GPR64": _gpr("r", 16), "GPR32": _gpr("r", 16),
            "FPR": _gpr("f", 16), "AR": _gpr("a", 16),
            "VR": _gpr("v", 32), "CC": ["cc"],
        },
        "abi": {"name": "s390x ELF ABI", "args": ["r2","r3","r4","r5","r6"],
                "returns": ["r2"], "fpr_args": ["f0","f2","f4","f6"],
                "fpr_returns": ["f0","f2","f4","f6"],
                "callee_saved": [f"r{i}" for i in range(6, 16)],
                "stack_pointer": "r15", "frame_pointer": "r11",
                "stack_alignment": 8},
        "extensions": [
            "vector (SIMD)", "DFP", "BFP", "HFP", "transactional-execution",
            "guarded-storage", "distinct-operands", "load-store-on-condition",
            "high-word", "interlocked-access", "vector-enhancements-1",
            "vector-enhancements-2", "DEFLATE-conversion", "miscellaneous-extensions",
        ],
        "encodings": ["E", "I", "RI", "RIL", "RRE", "RX", "RXY", "RS", "RSI",
                      "SI", "SIL", "SS", "SSE", "VRI", "VRR", "VRS", "VRX", "VRV"],
    },
    "m68k": {
        "isa": "Motorola 68000 (m68k/ColdFire)",
        "word_bits": 32, "address_bits": 32, "instruction_bits": [16, 32, 48, 64, 80],
        "endianness": "big",
        "registers": {"data": _gpr("d", 8), "address": _gpr("a", 8),
                      "fp": _gpr("fp", 8),
                      "special": ["pc", "sr", "ccr", "fpcr", "fpsr", "fpiar"]},
        "register_aliases": {"sp": "a7", "usp": "a7", "ssp": "a7", "isp": "a7"},
        "register_classes": {"DATA": _gpr("d", 8), "ADDR": _gpr("a", 8),
                             "FPR": _gpr("fp", 8), "CCR": ["ccr"], "SR": ["sr"]},
        "abi": {"name": "m68k System V (cdecl)",
                "args": ["d0", "d1"], "returns": ["d0", "d1"],
                "callee_saved": [f"d{i}" for i in range(2, 8)] + [f"a{i}" for i in range(2, 7)],
                "stack_pointer": "a7", "frame_pointer": "a6", "base_pointer": "a5",
                "stack_alignment": 2},
        "extensions": [
            "68000", "68010", "68020", "68030", "68040", "68060", "ColdFire",
            "FPU (68881/68882)", "MMU", "bitfield", "MAC/EMAC", "DSP", "CPU32",
        ],
        "encodings": ["variable-length", "extension-words", "effective-address (EA)"],
    },
    "hexagon": {
        "isa": "Qualcomm Hexagon VLIW DSP",
        "word_bits": 32, "address_bits": 32, "instruction_bits": 32,
        "endianness": "little",
        "registers": {"gpr": _gpr("r", 32), "predicate": _gpr("p", 4),
                      "vector": _gpr("v", 32), "vector_pred": _gpr("q", 4),
                      "special": ["pc", "gp", "ugp", "usr", "sa0", "sa1",
                                  "m0", "m1", "lc0", "lc1", "c5", "p3:0"]},
        "register_aliases": {"sp": "r29", "fp": "r30", "lr": "r31"},
        "register_classes": {"GPR": _gpr("r", 32), "PRED": _gpr("p", 4),
                             "VECTOR": _gpr("v", 32), "QPRED": _gpr("q", 4)},
        "abi": {"name": "Hexagon ABI",
                "args": [f"r{i}" for i in range(6)], "returns": ["r0", "r1"],
                "callee_saved": [f"r{i}" for i in range(16, 28)],
                "stack_pointer": "r29", "frame_pointer": "r30", "link_register": "r31",
                "stack_alignment": 8},
        "extensions": [
            "V60", "V62", "V65", "V66", "V67", "V68", "V69", "V73",
            "HVX", "HVX128", "audio", "Zreg", "compound", "multi-slots",
            "duplex", "VLIW",
        ],
        "encodings": ["packet", "fixed32", "duplex", "compound"],
    },
}


def sleigh_candidate_roots() -> tuple["Path", ...]:
    """Return the candidate SLEIGH spec roots in priority order.

    The historical layout used ``devtools/archspec/sleighlib``; the bundled
    Ghidra processor specifications now live in
    ``devtools/archspec/Ghidra-CPU``.  The installed :mod:`domsleigh` library
    (``domlibs/domsleigh``) ships its own processor bank under
    ``domlibs/domsleigh/bank`` and is preferred as the primary in-repo
    fallback.  Probing every known location (and ``$SLEIGH_LIB``) keeps
    discovery working across all layouts.
    """
    from pathlib import Path
    import os

    here = Path(__file__).resolve()
    repo = here.parents[3]
    candidates: list[Path] = []
    configured = os.environ.get("SLEIGH_LIB")
    if configured:
        candidates.append(Path(configured))
    candidates.extend(
        [
            repo / "domlibs" / "domsleigh" / "bank",
            repo / "devtools" / "archspec" / "Ghidra-CPU",
            repo / "devtools" / "archspec" / "sleighlib",
            repo / "dev-salvo" / "sleighlib",
            here.parent / "sleighlib",
        ]
    )
    return tuple(candidates)


def _sleigh_root() -> str:
    candidates = sleigh_candidate_roots()
    for candidate in candidates:
        if candidate.exists():
            return str(candidate)
    return str(candidates[0])


def _sleigh_processor_root(sources: Sequence[str]) -> str | None:
    if not sources:
        return None
    from pathlib import Path

    language_dir = Path(sources[0]).parent
    if language_dir.name == "languages" and language_dir.parent.name == "data":
        return str(language_dir.parent.parent)
    return str(language_dir)


def _sleigh_capability_metadata(descriptor: Any) -> dict[str, Any]:
    slaspec_sources = list(descriptor.slaspec)
    pspec_sources = list(descriptor.pspec)
    cspec_sources = list(getattr(descriptor, "cspec", ()))
    sources = slaspec_sources or pspec_sources
    return {
        "sleigh_family": descriptor.family,
        "sleigh_name": descriptor.name,
        "sleigh_variant": descriptor.name,
        "sleigh_processor_root": _sleigh_processor_root(sources),
        "sleigh_sources": slaspec_sources,
        "pspec_sources": pspec_sources,
        "cspec_sources": cspec_sources,
        "sleigh_serializers": ["json", "yaml", "pcps", "pdps"],
        "sleigh_request_items": [
            "isa", "registers", "register_set", "spaces", "contexts",
            "opcodes", "mnemonics", "semantics", "tokens", "constructors",
            "macros", "pcps", "pdps", "pspec", "cspec", "slaspec",
        ],
        "pcps": {"available": True, "format": "pcps", "lazy": True},
        "pdps": {"available": bool(slaspec_sources), "format": "pdps", "lazy": True},
    }


def _register_sleigh_catalog() -> None:
    """Expose every bundled SLEIGH variant through the backend catalog."""
    try:
        from domsleigh import discover_architectures

        descriptors = discover_architectures(_sleigh_root())
    except (FileNotFoundError, ModuleNotFoundError, OSError):
        return
    for descriptor in descriptors:
        key = descriptor.name.lower().replace("-", "_").replace(".", "_")
        if key in ARCH_SPECS:
            continue
        metadata = _sleigh_capability_metadata(descriptor)
        ARCH_SPECS[key] = {
            "isa": f"{descriptor.family} {descriptor.name}",
            "word_bits": 0, "address_bits": 0, "instruction_bits": 0,
            "endianness": "unknown", "registers": {}, "register_classes": {},
            "abi": {"name": "SLEIGH-defined"},
            "extensions": list(descriptor.extensions), "encodings": [],
            **metadata,
        }


_register_sleigh_catalog()


# Fact-checked per-target details that are orthogonal to the register/ABI
# tables above: triple spellings, the object container a backend emits by
# default, the calling conventions the target must support, and the minimum
# instruction alignment.  They are applied with ``setdefault`` so a SPECS
# entry may override any of them locally.
_ARCH_ENRICHMENT: dict[str, dict[str, Any]] = {
    "aarch64": {
        "target_triples": ["aarch64-linux-gnu", "aarch64-none-elf", "aarch64-apple-darwin", "aarch64-pc-windows-msvc"],
        "llvm_target": "aarch64",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["AAPCS64", "Darwin-arm64", "Win64-ARM64"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "amd64": {
        "target_triples": ["x86_64-linux-gnu", "x86_64-apple-darwin", "x86_64-pc-windows-msvc", "x86_64-unknown-freebsd"],
        "llvm_target": "x86_64",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["SysV-AMD64", "Win64", "Linux-kernel"],
        "instruction_alignment": 1, "stack_growth": "down",
    },
    "x86": {
        "target_triples": ["i386-linux-gnu", "i686-pc-windows-msvc", "i386-apple-darwin", "i686-w64-mingw32"],
        "llvm_target": "i386",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["cdecl", "stdcall", "fastcall", "thiscall", "regparm"],
        "instruction_alignment": 1, "stack_growth": "down",
    },
    "arm32": {
        "target_triples": ["armv7-linux-gnueabihf", "arm-none-eabi", "armv7-w64-mingw32", "armv7a-none-eabi"],
        "llvm_target": "arm",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["AAPCS32", "AAPCS-VFP", "APCS"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "avr": {
        "target_triples": ["avr-unknown-unknown", "avr-none-elf"],
        "llvm_target": "avr",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["AVR-GCC", "AVR-EABI"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "bpf": {
        "target_triples": ["bpfel", "bpfeb", "bpfel-unknown-none", "bpf"],
        "llvm_target": "bpf",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["eBPF-helper", "BPF-to-BPF"],
        "instruction_alignment": 8, "stack_growth": "down",
    },
    "mips64": {
        "target_triples": ["mips64-linux-gnuabi64", "mips64el-linux-gnuabin32", "mips64-none-elf"],
        "llvm_target": "mips64",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["o64", "n32", "n64", "O32"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "mips32": {
        "target_triples": ["mips-linux-gnu", "mipsel-linux-gnu", "mipsel-none-elf"],
        "llvm_target": "mips",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["o32", "O32-FP64"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "ppc64": {
        "target_triples": ["powerpc64le-linux-gnu", "powerpc64-linux-gnu", "powerpc64le-unknown-linux-musl"],
        "llvm_target": "powerpc64le",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["ELFv2", "ELFv1"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "ppc32": {
        "target_triples": ["powerpc-linux-gnu", "powerpc-none-eabi", "powerpc-unknown-linux-musl"],
        "llvm_target": "powerpc",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["SysV/EABI", "AIX"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "riscv64": {
        "target_triples": ["riscv64-linux-gnu", "riscv64-unknown-elf", "riscv64-unknown-linux-musl"],
        "llvm_target": "riscv64",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["LP64", "LP64D", "LP64F"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "riscv32": {
        "target_triples": ["riscv32-linux-gnu", "riscv32-unknown-elf", "riscv32-unknown-linux-musl"],
        "llvm_target": "riscv32",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["ILP32", "ILP32D", "ILP32F"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "sparc64": {
        "target_triples": ["sparc64-linux-gnu", "sparc64-sun-solaris", "sparc-unknown-linux-gnu"],
        "llvm_target": "sparcv9",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["SPARC-V9", "SPARC-V8"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "loongarch64": {
        "target_triples": ["loongarch64-linux-gnu", "loongarch64-unknown-linux-gnu"],
        "llvm_target": "loongarch64",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["LP64D", "LP64F", "LP64S"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "loongarch32": {
        "target_triples": ["loongarch32-linux-gnu", "loongarch32-unknown-linux-gnu"],
        "llvm_target": "loongarch32",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["ILP32D"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "tricore": {
        "target_triples": ["tricore-elf", "tricore-none-elf"],
        "llvm_target": "tricore",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["TriCore-EABI"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "spirv": {
        "target_triples": ["spirv32-unknown-vulkan", "spirv64-unknown-vulkan", "spirv32-unknown-opencl"],
        "llvm_target": "spirv",
        "object_format": "SPIR-V module", "object_suffix": ".spv",
        "calling_conventions": ["SPIR-V logical layout"],
        "instruction_alignment": 4, "stack_growth": "none",
    },
    "directx": {
        "target_triples": ["dxil-unknown-shadermodel6.0", "dxil-unknown-shadermodel6.8"],
        "llvm_target": "directx",
        "object_format": "DXBC/DXIL", "object_suffix": ".dxil",
        "calling_conventions": ["DXIL signature layout"],
        "instruction_alignment": 4, "stack_growth": "none",
    },
    "amdgpu": {
        "target_triples": ["amdgcn-amd-amdhsa", "amdgcn-unknown-amdhsa"],
        "llvm_target": "amdgcn",
        "object_format": "ELF64 HSA code object", "object_suffix": ".hsaco",
        "calling_conventions": ["AMDGPU-HSA-kernel", "AMDGPU-AMDHSA-device"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "nvptx": {
        "target_triples": ["nvptx64-nvidia-cuda", "nvptx-nvidia-cuda"],
        "llvm_target": "nvptx64",
        "object_format": "PTX/cubin/fatbin", "object_suffix": ".ptx",
        "calling_conventions": ["NVPTX-kernel", "NVPTX-device"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
    "wasm": {
        "target_triples": ["wasm32-unknown-unknown", "wasm32-wasi", "wasm64-unknown-unknown"],
        "llvm_target": "wasm32",
        "object_format": "WebAssembly module", "object_suffix": ".wasm",
        "calling_conventions": ["Wasm-stack", "Wasm-C-ABI"],
        "instruction_alignment": 1, "stack_growth": "up",
    },
    "s390x": {
        "target_triples": ["s390x-linux-gnu", "s390x-ibm-linux", "s390x-unknown-linux-gnu", "s390x-linux-musl"],
        "llvm_target": "systemz",
        "object_format": "ELF64", "object_suffix": ".o",
        "calling_conventions": ["s390x-ELF", "XPLINK64", "GHC"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "m68k": {
        "target_triples": ["m68k-linux-gnu", "m68k-unknown-elf", "m68k-none-elf"],
        "llvm_target": "m68k",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["m68k-cdecl", "m68k-fastcall"],
        "instruction_alignment": 2, "stack_growth": "down",
    },
    "hexagon": {
        "target_triples": ["hexagon-unknown-linux", "hexagon-unknown-elf", "hexagon-unknown-linux-musl"],
        "llvm_target": "hexagon",
        "object_format": "ELF32", "object_suffix": ".o",
        "calling_conventions": ["Hexagon", "Hexagon-HVX"],
        "instruction_alignment": 4, "stack_growth": "down",
    },
}


def _apply_enrichment() -> None:
    """Merge the fact-checked target details into the canonical specs."""
    for name, extra in _ARCH_ENRICHMENT.items():
        spec = ARCH_SPECS.get(name)
        if spec is None:
            continue
        for key, value in extra.items():
            spec.setdefault(key, deepcopy(value))


_apply_enrichment()


def validate_arch_spec(name: str, spec: Mapping[str, Any]) -> None:
    """Validate the fields consumed by instruction selection and ABI lowering."""
    required = {"isa", "word_bits", "address_bits", "instruction_bits", "endianness",
                "registers", "register_classes", "abi", "extensions", "encodings"}
    missing = sorted(required - spec.keys())
    if missing:
        raise ValueError(f"{name}: architecture descriptor is missing {missing}")
    registers = spec["registers"]
    classes = spec["register_classes"]
    abi = spec["abi"]
    if not isinstance(registers, Mapping) or not isinstance(classes, Mapping) or not isinstance(abi, Mapping):
        raise TypeError(f"{name}: registers, register_classes, and abi must be mappings")
    known = {
        str(register)
        for group in registers.values()
        if isinstance(group, Sequence) and not isinstance(group, (str, bytes))
        for register in group
    }
    aliases = spec.get("register_aliases", {})
    if not isinstance(aliases, Mapping):
        raise TypeError(f"{name}: register_aliases must be a mapping")
    for alias, register in aliases.items():
        if register not in known:
            raise ValueError(f"{name}: alias {alias!r} targets unknown register {register!r}")
        known.add(str(alias))
    for field in ("args", "returns", "caller_saved", "callee_saved", "fpr_callee_saved"):
        values = abi.get(field, ())
        if isinstance(values, Sequence) and not isinstance(values, (str, bytes)):
            unknown = [str(register) for register in values if register not in known and "-" not in str(register)]
            if unknown:
                raise ValueError(f"{name}: ABI field {field!r} contains unknown registers {unknown}")
    alignment = abi.get("stack_alignment")
    if alignment is not None and (not isinstance(alignment, int) or alignment <= 0 or alignment & (alignment - 1)):
        raise ValueError(f"{name}: stack_alignment must be a positive power of two")
    triples = spec.get("target_triples")
    if triples is not None:
        if not isinstance(triples, Sequence) or isinstance(triples, (str, bytes)) or not triples:
            raise ValueError(f"{name}: target_triples must be a non-empty sequence of strings")
        if not all(isinstance(triple, str) and triple for triple in triples):
            raise ValueError(f"{name}: target_triples entries must be non-empty strings")
    conventions = spec.get("calling_conventions")
    if conventions is not None:
        if not isinstance(conventions, Sequence) or isinstance(conventions, (str, bytes)) or not conventions:
            raise ValueError(f"{name}: calling_conventions must be a non-empty sequence")
    instr_alignment = spec.get("instruction_alignment")
    if instr_alignment is not None and (
        not isinstance(instr_alignment, int) or instr_alignment <= 0 or instr_alignment & (instr_alignment - 1)
    ):
        raise ValueError(f"{name}: instruction_alignment must be a positive power of two")
    growth = spec.get("stack_growth")
    if growth is not None and growth not in {"down", "up", "none"}:
        raise ValueError(f"{name}: stack_growth must be one of 'down', 'up', 'none'")


def get_arch_spec(arch: str) -> dict[str, Any]:
    """Return a defensive copy of the canonical architecture description."""
    key = arch.lower().replace("-", "").replace("_", "")
    aliases = {"aarch64": "aarch64", "arm64": "aarch64", "x8664": "amd64", "x86_64": "amd64",
               "x86": "x86", "i386": "x86", "i486": "x86", "i586": "x86",
               "i686": "x86", "ia32": "x86", "arm32": "arm32", "aarch32": "arm32",
               "arm": "arm32", "armv7": "arm32", "thumb": "arm32", "thumb2": "arm32",
               "eBPF".lower(): "bpf", "riscv": "riscv64", "rv64": "riscv64",
               "rv32": "riscv32", "powerpc64": "ppc64", "powerpc": "ppc32",
               "ppc": "ppc32", "ppc64le": "ppc64", "mips": "mips32", "mipsel": "mips32",
               "mips64el": "mips64", "loongarch": "loongarch64", "la64": "loongarch64",
               "sparcv9": "sparc64", "wasm32": "wasm", "wasm64": "wasm",
               "spv": "spirv", "spirv": "spirv", "opencl": "spirv", "vulkan": "spirv",
               "dxil": "directx", "dxbc": "directx", "hlsl": "directx", "dx": "directx",
               "gcn": "amdgpu", "radeon": "amdgpu", "rdna": "amdgpu", "cdna": "amdgpu",
                "hsa": "amdgpu", "ptx": "nvptx", "cuda": "nvptx", "sass": "nvptx",
                "tricore": "tricore",
                "s390x": "s390x", "s390": "s390x", "systemz": "s390x", "sysz": "s390x",
                "m68k": "m68k", "m68000": "m68k", "68000": "m68k", "coldfire": "m68k",
                "hexagon": "hexagon", "qdsp6": "hexagon"}
    return deepcopy(ARCH_SPECS[aliases.get(key, key)])


def list_architectures() -> tuple[str, ...]:
    """Return canonical backend architecture keys, including SLEIGH variants."""
    return tuple(sorted(ARCH_SPECS))


for _name, _spec in ARCH_SPECS.items():
    validate_arch_spec(_name, _spec)
