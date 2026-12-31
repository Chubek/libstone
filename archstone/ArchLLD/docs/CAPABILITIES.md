# ArchLLD capability inventory

This is a **partial inventory**, not a production-readiness certification.
“Tested” below refers to the repository tests on Linux, not to all inputs or
platforms. The 0.2 API, provider-specific documentation, and explicit error
paths remain authoritative for details. Optional providers must be enabled
separately. Guest preparation does not imply authorization or ability to run
guest code.

| Area | Status and scope | Evidence and limitations |
|---|---|---|
| Native linking | Partial: freestanding little-endian AMD64 ELF64 static executables; exact single-object relocatable preservation | `LINKER.md`, `tests/link_test.cpp`; native PE, Mach-O, general ELF32/other architectures and full dynamic linking are missing. ObjChain is a separate optional provider, not the native pipeline. |
| ELF loading | Partial: virtual preparation of selected AMD64, AArch64, RV64 and i386 relocations, TLS templates and lifecycle metadata | `ELF-LOADER.md`, `tests/elf_loader_test.cpp`; PT_INTERP, symbol versions, IFUNC, TLS relocations and guest execution are unsupported. |
| PE loading | Partial: PE32/PE64 guest inspection and preparation, selected fixups, imports, exports and TLS metadata | `LOADER.md`, `tests/loader_test.cpp`; Windows personality, foreign execution, bound imports and native TLS lifecycle are not implemented. Windows execution was not tested. |
| Mach-O loading | Partial: thin 64-bit AMD64/AArch64, selected classic and chained fixups | `MACHO-LOADER.md`, `tests/macho_loader_test.cpp`; authenticated pointers, TLS and guest execution are unsupported. Native macOS validation is outstanding. |
| Native system loading | Delegated to the operating system | `LOADER.md`, `tests/platform_test.cpp`; Linux host fixture tested. Other platforms require native validation. |
| LLX-A and proofs | Partial: LibProof kernel replay of local relocation and layout arithmetic; bounded Henpeck affine proofs | `LLX.md`, `tests/proof_test.cpp`, `tests/loader_proof_test.cpp`; not a proof of complete linking, correct symbol selection, input authenticity, ISA behavior or safety. |
| Dependency graphs | Partial: graph export, reachability and strongly connected components | `src/graph.cpp`, `tests/graph_test.cpp`; complete transactional semantic graph rewrites and proof traces are not established. |
| Persistence | Partial: ZethaDB ZethaLOG artifacts and snapshots, fork, restore, optimistic commit and cache reuse | `SESSIONS.md`, `tests/session_test.cpp`, `tests/integration.py`; batches are not atomic and full dependency-level incremental layout is missing. Historical-format fixtures and crash recovery still need independent testing. |
| Extensions | Partial: native callbacks, restricted LD scripts, policy proposals and optional Extens1bl integration | `EXTENSIONS.md`, `tests/extensions_test.cpp`, `tests/policy_test.cpp`; full LD grammar, real LTO and binary translation are not established. Interpreter adapters were not tested in this run. |
| Debug information | Partial: Yellowstone-backed, uncompressed DWARF4/5 line mappings and selected AMD64 debug relocations | `DEBUG.md`, `tests/debug_test.cpp`; compressed, split, indexed and grouped DWARF, PDB and dSYM support are missing or unverified. |
| IPC | Partial: IPCtk local POSIX pipe service | `IPC.md`, `tests/ipc_test.cpp`; Windows IPC, negotiated streaming, authorization and service isolation remain incomplete. |
| SDK and CLI | Partial: C, C++, Python and CLI interfaces | `EMBEDDING.md`, `tests/embedding_test.c`, `tests/embedding_cpp_test.cpp`, `tests/integration.py`; broad versioned provider contracts and relocated installed-consumer testing remain incomplete. |
| Platforms | Linux tests only for this integration | CTest Debug build with Extens1bl and ObjChain disabled, Yellowstone and IPCtk enabled. Windows, macOS and BSD native test evidence is outstanding; updated sparse CI checkout is unverified on those systems. |

This inventory does not replace the required source-by-source audit, exhaustive
format/relocation matrix, sanitizer and fuzzing campaign, cross-platform
validation, historical session compatibility tests, or performance benchmarks.
