# Amalgam8 REPLGen patch archive

Base: Chubek/libstone master a34e1a5ec9f3852e41b549049d4872f3c72746a9.
14 ordered Git format-patches. 32 files, 1,984 added lines, one removed line.
Canonical implementation: cornerstone/Amalgam8/REPLGen.
Compatibility plugin entry: cornerstone/Amalgam8/plugins/REPLGen.

Apply all patches as a series, in lexical order, against the base (or review
conflicts if applying against a later revision):

    unzip REPLGen-Patches.zip -d replgen-patches
    git am --whitespace=error replgen-patches/*.patch

The complete series is the supported build state. No changes were pushed.
Check BASE_COMMIT, RESULT_TREE and SHA256SUMS for identity and replay evidence.

Build/test:

    cd cornerstone/Amalgam8/REPLGen
    make check
    make check-sanitize
    build/lua-repl

README.md in the applied subsystem explains Xtl linking, Python SDK source
generation, native and scripting extensions, keyboard commands and trust
boundaries. It includes a real CCAMR adapter and optional real Xtl adapter.
See VERIFICATION.md for actual test configuration and limitations.
