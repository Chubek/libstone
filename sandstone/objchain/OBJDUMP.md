# ObjChain disassembly viewer

`objchain-objdump` displays AMD64 ELF64 relocatable objects. It uses GNU
`objdump` from `PATH` as its instruction decoder and displays relocation
records alongside instructions; GNU binutils must therefore be installed.
The backend is executed directly, not through a shell. Unlike the native
object reader, this viewer accepts inputs according to GNU objdump's ELF
support, after checking the ELF class, byte order, machine, and file type.

```
objchain-objdump [--plain] [--all] [--intel] [--demangle] [--no-bytes] [--light] [--section NAME] [--] INPUT.o
```

By default only executable sections are decoded. `--all` disassembles all
sections, including data; bytes interpreted there are not necessarily
instructions. `--section` limits output to a named section. `--intel` selects
Intel rather than the default AT&T syntax. `--demangle` displays demangled
C++ names; `--no-bytes` hides the raw instruction byte column. The decoder
displays symbols, relocations and byte directives for undecodable bytes. Use `--plain` for
noninteractive output; redirected input or output also selects plain mode.
Combined decoder output and diagnostics are capped at 64 MiB. For terminal
safety, non-ASCII and control bytes in both streams are replaced with `?`
(except tabs and newlines); warnings are forwarded to standard error. Output
is discarded if the decoder fails.

In the terminal viewer, `j`/`k` or the arrow keys scroll, Space/`b` pages,
`g`/`G` moves to the start/end, `/` begins a case-sensitive literal search,
Enter searches, `n`/`N` repeats forwards/backwards, and `q` quits. The default
theme is dark; `--light` selects a light theme. Search input is currently ASCII.

For a manual standalone build from the repository root:

```
c++ -std=c++20 -Ithird_party/ttypack/include sandstone/objchain/objdump.cpp -o objchain-objdump
python3 sandstone/objchain/tests/objdump.py ./objchain-objdump
```
