# Cornerstone

Cornerstone contains standalone tools and toolchain generators.

| Project | Entry point | Purpose |
| --- | --- | --- |
| [ArchBox](ArchBox/) | `cmake -S cornerstone/ArchBox -B build-archbox` | Linux sandbox launcher and embedding library with project profiles, plugins, and Mune scripting. |
| [Aurocks](Aurocks/) | `cmake -S cornerstone/Aurocks -B build-aurocks` | Native generator for scannerless C99 parsers, with Firestone LibLR analysis, a linked LibGLR backend, and sandboxed Lua extensions. |
| [ASDL](ASDL/) | [`ASDL/scripts/asdl.pl`](ASDL/scripts/asdl.pl) | Generate C11 ASTs, visitors and runtimes from ASDL schemas. |
| [LLSynth](LLSynth/) | [`LLSynth/scripts/llsynth.pl`](LLSynth/scripts/llsynth.pl) | Generate language tools in Python, C or C++ from LLSynth specifications. |
| [Archon](Archon/) | `cd cornerstone/Archon && python3 -m archon --help` | Compile architecture descriptions for assembly, disassembly, interpretation, and standalone C99 emulation. |
| [Shiba30](Shiba30/) | `cmake -S cornerstone/Shiba30 -B build/shiba` | MuLL-driven C23 front end with native preprocessing, LibLR syntax contracts and a C SDK. |
| [Dynamo](Dynamo/) | [`Dynamo/README.md`](Dynamo/README.md) | Specification and example corpus for synthesising multi-level IRs, with semantic-facet profiles, contracts and Pebble bindings. A scaffold: no driver is built yet. |

The Perl implementation of Aurocks is available at
[`Aurocks/scripts/aurocks.pl`](Aurocks/scripts/aurocks.pl).
See [Sandstone ObjChain](../sandstone/objchain/) for ELF object inspection and
linking.
