# Dependencies

No new third-party source or binary is vendored in ArchASM.

The native bridge uses the repository's existing Moonstone QMR, ArchBFO,
Firestone LibLR and Yellowstone qdwarf. The Python SDK uses the actual
ArchML and ArchBE TargetIR Python packages. NeoTMG (Perl), LLSynth and
optionally Extens1bl are the existing tools, not replacements. QMR builds the
existing third_party/lua and third_party/kaguya; the optional Xtl provider
uses its existing PCRE2, libtommath, Zlib, UTF8Proc and Firestone dependencies.
Their original licensing remains applicable. Installation copies necessary
existing runtime packages and descriptors, not generated external toolchains.

Toolchain requirements: GCC/Clang C++20 with 128-bit integer support, C11,
CMake 3.20+, Perl 5.20+ with core modules, Python 3.10+ and optionally CPython
development/embedding libraries. GNU binutils and Khronos SPIRV-Tools are
independent test oracles rather than runtime assemblers. The SPIR-V sample
was validated with the Debian spirv-tools 2025.1~rc1-1 executable. That tool
is not bundled or required for assembly.
