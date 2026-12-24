-- Bare-metal alternative. It deliberately uses the same reviewed native
-- RISCV64IM/LP64 backend but marks os = "none", so Linux libc is rejected.
return {
    triple = "riscv64-unknown-elf",
    architecture = "RISCV64IM",
    abi = "LP64",
    os = "none",
    -- The default environment for this bare-metal triple. Cephyr.toml can
    -- override fields (including [triples."riscv64-unknown-elf"]), as can the
    -- command line.
    environment = "freestanding",
    specification = "@archon/stdspec/riscv/rv64im.arch",

    assembler = { "@package/sandstone-as" },
    assemble_flags = { "--bank", "@bank/rv64im.symas", "-f", "elf" },
    linker = { "@package/objchain", "host-link", "riscv64-unknown-elf-ld" },
    link_flags = { "-m", "elf64lriscv" },
    archiver = { "ar" },
}
