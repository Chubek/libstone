KernCC / KernIR: 14 ordered Git patches
========================================

Repository: https://github.com/Chubek/libstone
Base: a1911ee2e663114bffd6a2804a4096770a17c85e
Result commit (local): feca38fec636915ff3877ae58e6e3688058e5446
Result tree: 73e396ab56a9c20455acf4d0276b34330ea4f971
38 files changed, 2,129 insertions, 1 deletion.
No changes were pushed.

To apply on a clean checkout based on the stated commit:

    unzip KernCC-Patches.zip -d KernCC-Patches
    cd libstone
    git am ../KernCC-Patches/0*.patch

The complete ordered series was replayed on a clean checkout of the exact
base using git am. Its resulting Git tree exactly matched the implementation.

Patch map
---------
01. KernIR module and typed-node verifier
02. Canonical JSON, framed binary representation and SHA-256 integrity
03. Shiba30 C11 preprocessing selection
04. One-and-Done / Ever-Lasting presets, custom options and source filters
05. Checked Shiba30 AST capture, semantic bindings and export extraction
06. Millstone manifest dependency and implementation-switch resolver
07. Amalgam8 native-form SDK and checked AMIR scalar lowering
08. NeoTMG IDLGen KrnIDL and portable projections
09. Native objects, archives and ELF shared libraries with embedded IDL
10. DynLOAD pre-load section extraction
11. DynIDL descriptor validation and typed scalar calls
12. Versioned C11 API, ownership and configurable filters
13. Separate KernCC and KernIR CLIs, reporting targets
14. Native replay hardening, Wasm32, portable WIT/Protobuf projections,
    Makefile, SDK tests, documentation and integration

Build instructions and scope: millstone/kerncc/README.md after applying.
Build the patched Shiba30 and DynLOAD first, then make -C millstone/kerncc
with SHIBA_LIBDIR and DYNLOAD_LIBDIR pointing to their library directories.

Verified:
- Strict C11/C++20 builds (-Wall -Wextra -Werror for KernCC).
- Actual analyzed Shiba30 AST capture, C11 preprocessor selection, both presets,
  C and C++ callbacks, custom configuration and result lifetime.
- Native checked AMIR output; unsupported pointer-heavy semantic transpilation
  rejected rather than translated incorrectly.
- 40,401 native scalar differential calls; 41,401 independent Node Wasm calls.
- ELF .interface -> actual NeoTMG KrnIDL -> DynLOAD -> DynIDL typed invocation.
- WIT and Protobuf projection through actual NeoTMG IDLGen.
- Static archive linked into an independent C11 executable.
- Catalog parsed over 2,800 entries; actual ring kernel compiled to a shared
  object and exercised for allocation, FIFO, full/empty conditions and release.
- Corrupt interface rejection and failed compiler output preservation.
- Installed C11/C++20 SDK consumers and installed CLI.
- Exactly 14 patches replayed into the matching clean Git tree.

Scope: this is a working initial implementation of the requested architecture.
Native builds and loader tests target Linux ELF. Structured AMIR/Wasm are
explicitly bounded scalar subsets, native C uses the actual C compiler,
and pointer/resource bindings need explicit contracts. Full MLVM/DSRTOS,
general specialization, remote RPC execution and Henpeck proof production
are not implemented; reporting/obligation artifacts do not imply proofs.
SHA-256 detects corruption; it is not authentication.
