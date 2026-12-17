from __future__ import annotations

import importlib.util
import unittest

from domainlet.bekern.arch._archops import arch_override, fixed_encoding
from domainlet.bekern.arch._binformat_facts import BINFORMAT_SPECS, get_binformat_spec
from domainlet.bekern.arch.aarch64_abi import KERNEL as AARCH64_ABI
from domainlet.bekern.arch.aarch64_encoding import KERNEL as AARCH64_ENCODING
from domainlet.bekern.arch.aarch64_sve import KERNEL as AARCH64_SVE
from domainlet.bekern.arch.amd64_abi import KERNEL as AMD64_ABI
from domainlet.bekern.arch.amd64_binformat import KERNEL as AMD64_BINFORMAT
from domainlet.bekern.arch.amdgpu_compute import KERNEL as AMDGPU_COMPUTE
from domainlet.bekern.arch._arch_specs import (
    ARCH_SPECS,
    arch_stem,
    get_arch_spec,
    validate_arch_spec,
)
from domainlet.bekern.arch.riscv64_encoding import KERNEL as RISCV64_ENCODING
from domainlet.bekern.arch.coverage import kernel_layers, missing_layers


class ArchStemTests(unittest.TestCase):
    def test_family_suffixes_are_stripped(self) -> None:
        cases = {
            "bekern.arch.amd64_avx2": "amd64",
            "bekern.arch.amd64_avx512": "amd64",
            "bekern.arch.aarch64_sme": "aarch64",
            "bekern.arch.bpf_btf": "bpf",
            "bekern.arch.riscv64_rvv": "riscv64",
            "bekern.arch.wasm_simd128": "wasm",
            "bekern.arch.loongarch64_lasx": "loongarch64",
            "bekern.arch.aarch64_binformat": "aarch64",
            "bekern.arch.amdgpu_compute": "amdgpu",
        }
        for module, expected in cases.items():
            self.assertEqual(arch_stem(module), expected)

    def test_extended_families_receive_architecture_metadata(self) -> None:
        from domainlet.bekern.arch.amd64_avx2 import KERNEL as AVX2

        self.assertEqual(AVX2.architecture.get("isa"), "AMD64 / x86-64")


class ArchSpecTests(unittest.TestCase):
    def test_architecture_layers_expose_coverage_gaps(self) -> None:
        layers = kernel_layers()
        self.assertIn("riscv64_rvv", layers["riscv64"]["extension"])
        self.assertEqual(missing_layers("riscv64"), ())
        self.assertEqual(missing_layers("riscv32"), ("abi", "encoding"))
        self.assertEqual(missing_layers("unlisted"), ("abi", "encoding", "binformat"))

    def test_riscv_hard_float_saved_registers(self) -> None:
        expected = ["f8", "f9"] + [f"f{i}" for i in range(18, 28)]
        for name in ("riscv32", "riscv64"):
            self.assertEqual(get_arch_spec(name)["abi"]["fpr_callee_saved"], expected)

    def test_every_spec_validates_and_canonical_specs_are_enriched(self) -> None:
        for name, spec in ARCH_SPECS.items():
            validate_arch_spec(name, spec)
            if "sleigh_family" in spec:  # dynamically discovered from SLEIGH
                continue
            with self.subTest(spec=name):
                self.assertIn("target_triples", spec)
                self.assertTrue(spec["target_triples"])
                self.assertIn("object_format", spec)

    def test_sleigh_catalog_is_discovered(self) -> None:
        if importlib.util.find_spec("domsleigh") is None:
            self.skipTest("domsleigh is not installed")
        discovered = [name for name, spec in ARCH_SPECS.items() if "sleigh_family" in spec]
        self.assertGreater(len(discovered), 100)
        self.assertTrue(all(spec["isa"] for spec in ARCH_SPECS.values()))

    def test_sleigh_control_and_data_plane_helpers(self) -> None:
        if importlib.util.find_spec("domsleigh") is None:
            self.skipTest("domsleigh is not installed")
        from domainlet.bekern.arch import (
            load_sleigh_control_plane,
            load_sleigh_data_plane,
            request_sleigh_items,
        )

        try:
            pcps = load_sleigh_control_plane("BPF")
            pdps = load_sleigh_data_plane("BPF")
            request = request_sleigh_items("BPF", ["isa", "registers"])
        except (FileNotFoundError, KeyError):
            self.skipTest("BPF SLEIGH bank is not available")

        self.assertEqual(pcps.name, "BPF")
        self.assertGreater(len(pcps.registers), 0)
        self.assertEqual(pdps.name, "BPF")
        self.assertGreater(len(pdps.constructors), 0)
        self.assertEqual(set(request.data), {"isa", "registers"})

    def test_mips_alias_resolves_to_mips32(self) -> None:
        self.assertEqual(get_arch_spec("mips")["isa"], "MIPS32 (MIPS32r2/r5)")
        self.assertEqual(get_arch_spec("mips32")["abi"]["args"], ["$a0", "$a1", "$a2", "$a3"])

    def test_arm32_callee_saved_follows_aapcs(self) -> None:
        callee = ARCH_SPECS["arm32"]["abi"]["callee_saved"]
        self.assertEqual(callee, ["r4", "r5", "r6", "r7", "r8", "r10", "r11"])
        self.assertNotIn("r9", callee)

    def test_binformat_specs_are_enriched_and_cover_every_arch(self) -> None:
        self.assertTrue(set(BINFORMAT_SPECS) <= set(ARCH_SPECS))
        for name, spec in BINFORMAT_SPECS.items():
            with self.subTest(spec=name):
                self.assertIn("toolchain", spec)
                self.assertIn("linker", spec)
                self.assertEqual(spec["native_container"] in spec["containers"], True)
        self.assertEqual(get_binformat_spec("mips32")["elf"]["class"], "ELF32")

    def test_new_backend_architectures_resolve(self) -> None:
        self.assertEqual(get_arch_spec("s390x")["isa"], "IBM System z (z/Architecture)")
        self.assertEqual(get_arch_spec("s390x")["abi"]["args"], ["r2", "r3", "r4", "r5", "r6"])
        self.assertEqual(get_arch_spec("sysz")["isa"], "IBM System z (z/Architecture)")
        self.assertEqual(get_arch_spec("m68k")["abi"]["callee_saved"][:2], ["d2", "d3"])
        self.assertEqual(get_arch_spec("coldfire")["isa"], "Motorola 68000 (m68k/ColdFire)")
        self.assertEqual(get_arch_spec("hexagon")["abi"]["callee_saved"][0], "r16")

    def test_new_backend_binformat_facts(self) -> None:
        self.assertEqual(get_binformat_spec("s390x")["elf"], {"class": "ELF64", "endianness": "big", "machine": "EM_S390", "e_flags_note": "ELFOSABI_NONE; the high GPR bit is carried in st_other for XPLINK"})
        self.assertEqual(get_binformat_spec("m68k")["elf"]["machine"], "EM_68K")
        self.assertEqual(get_binformat_spec("hexagon")["elf"]["endianness"], "little")

    def test_capstone_alias_maps_s390x_and_m68k(self) -> None:
        from domainlet.bekern.arch import Architecture

        self.assertEqual(Architecture.from_name("s390x"), Architecture.SYSTEMZ)
        self.assertEqual(Architecture.from_name("m68k"), Architecture.M68K)



class AbiClassificationTests(unittest.TestCase):
    def test_aarch64_homogeneous_float_aggregate_uses_vector_registers(self) -> None:
        value = AARCH64_ABI.run(
            {
                "args": [
                    {"name": "i", "type": "i32"},
                    {"name": "h", "type": "f64", "elements": ["f64", "f64", "f64"]},
                ]
            },
            operation="classify_aapcs",
        )["result"]["value"]
        self.assertEqual(value["locations"]["i"], "x0")
        self.assertEqual(value["locations"]["h"], {"registers": ["v0", "v1", "v2"], "kind": "hfa"})

    def test_win64_uses_rcx_first_and_reserves_shadow_space(self) -> None:
        value = AMD64_ABI.run(
            {"args": ["a", "b", "c", "d", "e"], "convention": "Win64"},
            operation="classify_arg",
        )["result"]["value"]
        self.assertEqual(value["shadow_space"], 32)
        self.assertEqual(value["locations"]["a"], "rcx")
        self.assertEqual(value["locations"]["d"], "r9")
        self.assertEqual(value["locations"]["e"]["stack_offset"], 32)

    def test_sysv_amd64_uses_rdi_first(self) -> None:
        value = AMD64_ABI.run({"args": ["a"]}, operation="classify_arg")["result"]["value"]
        self.assertEqual(value["shadow_space"], 0)
        self.assertEqual(value["locations"]["a"], "rdi")

    def test_s390x_assigns_r2_first(self) -> None:
        from domainlet.bekern.arch.s390x_abi import KERNEL as S390X_ABI

        value = S390X_ABI.run(
            {"args": ["a", "b", "c", "d", "e", "f"]},
            operation="assign_regs_s390x",
        )["result"]["value"]
        self.assertEqual(value["locations"]["a"], "r2")
        self.assertEqual(value["locations"]["e"], "r6")
        self.assertIn("stack_offset", value["locations"]["f"])

    def test_m68k_assigns_data_registers_first(self) -> None:
        from domainlet.bekern.arch.m68k_abi import KERNEL as M68K_ABI

        value = M68K_ABI.run(
            {"args": ["a", "b", "c"]}, operation="assign_regs_m68k"
        )["result"]["value"]
        self.assertEqual(value["locations"]["a"], "d0")
        self.assertEqual(value["locations"]["b"], "d1")
        self.assertIn("stack_offset", value["locations"]["c"])

    def test_hexagon_assigns_r0_through_r5(self) -> None:
        from domainlet.bekern.arch.hexagon_abi import KERNEL as HEXAGON_ABI

        value = HEXAGON_ABI.run(
            {"args": ["a", "b", "c", "d", "e", "f", "g"]},
            operation="assign_regs_hexagon",
        )["result"]["value"]
        self.assertEqual(value["locations"]["a"], "r0")
        self.assertEqual(value["locations"]["f"], "r5")
        self.assertIn("stack_offset", value["locations"]["g"])


class VectorAndComputeTests(unittest.TestCase):
    def test_sve_choose_vl_is_scalable(self) -> None:
        value = AARCH64_SVE.run(
            {"vector_width": 256, "element_width": 32}, operation="choose_vl"
        )["result"]["value"]
        self.assertTrue(value["scalable"])
        self.assertEqual(value["lanes"], 8)

    def test_gpu_workgroup_limits_are_enforced(self) -> None:
        value = AMDGPU_COMPUTE.run(
            {"workgroup": [64, 4, 1], "wave_size": 64}, operation="manage_wavefronts"
        )["result"]["value"]
        self.assertEqual(value["total_threads"], 256)
        self.assertEqual(value["waves"], 4)
        self.assertTrue(value["valid"])
        self.assertEqual(value["memory_spaces"]["shared"], "LDS/addrspace(3)")

    def test_gpu_oversized_workgroup_reports_violation(self) -> None:
        value = AMDGPU_COMPUTE.run({"workgroup": [2048]}, operation="manage_wavefronts")["result"]["value"]
        self.assertFalse(value["valid"])
        self.assertEqual(value["violations"][0]["kind"], "workgroup-too-large")


class EncodingAndBinformatTests(unittest.TestCase):
    def test_fixed_encoding_table_matches_verified_bytes(self) -> None:
        self.assertEqual(fixed_encoding("bekern.arch.aarch64_encoding", "bti"), bytes.fromhex("1f2403d5"))
        self.assertEqual(fixed_encoding("bekern.arch.riscv64_encoding", "ebreak"), bytes.fromhex("73001000"))
        self.assertEqual(fixed_encoding("bekern.arch.s390x_encoding", "nop"), bytes.fromhex("0700"))
        self.assertEqual(fixed_encoding("bekern.arch.s390x_encoding", "br %r14"), bytes.fromhex("07fe"))
        self.assertEqual(fixed_encoding("bekern.arch.m68k_encoding", "rts"), bytes.fromhex("4e75"))
        self.assertEqual(fixed_encoding("bekern.arch.hexagon_encoding", "nop"), bytes.fromhex("0000007f"))
        self.assertIsNone(fixed_encoding("bekern.arch.unknown", "nop"))

    def test_textual_encoding_uses_the_fixed_table(self) -> None:
        value = AARCH64_ENCODING.run({"instruction": "bti"}, operation="encode_a64")["result"]["value"]
        self.assertEqual(value["hex"], "1f2403d5")
        value = RISCV64_ENCODING.run({"instruction": "ebreak"}, operation="encode_rv64i")["result"]["value"]
        self.assertEqual(value["hex"], "73001000")

    def test_relocation_records_carry_shaped_attributes(self) -> None:
        value = AMD64_BINFORMAT.run(
            {
                "relocations": [
                    {"type": "R_X86_64_PC32", "symbol": "foo"},
                    {"type": "R_X86_64_REX_GOTPCRELX", "symbol": "bar"},
                ]
            },
            operation="encode_relocation",
        )["result"]["value"]
        self.assertTrue(value["relocations"][0]["pcrel"])
        self.assertEqual(value["relocations"][0]["bits"], 32)

    def test_arch_override_declines_unknown_operations(self) -> None:
        self.assertIsNone(arch_override(AARCH64_ABI, "not_an_operation", {}))


if __name__ == "__main__":
    unittest.main()
