# ObjChain: 12 ordered patches for Chubek/libstone

Base: 0ca0ef6f189d798dc7ef8f4b7dad1abcf4789942, the ObjChain scaffold commit.
Apply from a clean checkout at this commit (or review/rebase if master moved):

    git am /absolute/path/to/objchain-patches/*.patch

The buildable CLI and integration land in patch 12. The source branch uses
`cornerstone/Xtl`; the pinned repository has no `cornerstone/Txl`.

| # | Change |
|--:|:--|
| 1 | Stable C object model and bounded, atomic binary I/O |
| 2 | Sections, symbols, and relocation records |
| 3 | Overflow-checked x86-64 fixups |
| 4 | Bounded ELF64 AMD64 relocatable reader |
| 5 | Native ELF64 relocatable writer |
| 6 | Object dumps and versioned S-expression export |
| 7 | Validating S-expression reader |
| 8 | Native partial link and explicit host-link adapter |
| 9 | Native Xtl callbacks and deferred symbol references |
| 10 | Xtl stdspec and sample layouts |
| 11 | Native freestanding static linker and ELF segment writer |
| 12 | CLI, executable link plans, build integration, and tests |

Build either profile from the repository root:

    cmake -S sandstone/objchain -B build/objchain -DOBJCHAIN_WITH_XTL=ON
    cmake --build build/objchain
    ctest --test-dir build/objchain --output-on-failure

Use `-DOBJCHAIN_WITH_XTL=OFF` for the core-only build. The Xtl build uses
development packages for LibTomMath, PCRE2, zlib, and utf8proc >=2.12.
The CLI tests use Python 3, the host C compiler, GNU `ld`, and `readelf`.

The implementation targets x86-64 Linux. Native linking does not implement
dynamic linking, archive extraction, COMDAT, or GNU linker-script semantics;
the CLI can delegate those jobs explicitly to a host linker. Xtl specs are
trusted executable code. See the patched ObjChain README for details.
