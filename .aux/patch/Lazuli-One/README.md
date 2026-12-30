# Lazuli Ruby 0.1 patch archive

Base: Chubek/libstone master **02fb32a743268187253628c57ee56b65aa02f54c**.

16 ordered Git format-patches. 68 files changed, 10,838 insertions and
20 deletions. The archive also contains a generated VM-only standalone
header, `standalone/Lazuli.hpp`, which was tested across independent C++20
translation units with no repository include paths.

Apply the full ordered series, not arbitrary individual patches:

    unzip Lazuli-Patches.zip -d lazuli-patches
    git am --whitespace=error lazuli-patches/*.patch

The complete series is the supported build state. BASE_COMMIT, RESULT_TREE,
RESULT_COMMIT and SHA256SUMS record identities. Nothing was pushed.

Build and try the implementation:

    cd headstone/Lazuli
    make check
    build/lazuli --features
    build/lazuli -e 'puts 2**100'
    build/lazuli --repl

For the optional MLVM backend (x86-64 POSIX, ELF64/System V ABI):

    make mlvm
    make check-native
    build/lazuli-native --native -e '6*7'
    build/lazuli-native --emit-native answer.o -e '6*7'

Or supply existing MLVM ILKERN and BEKERN static archives via MLVM_LIBS.
The native compiler generates actual native code for a verified closed
scalar Ruby profile, not general dynamic Ruby or arbitrary Ruby objects.

The implementation targets Ruby 3.3 behavior for its documented profile.
It is not a full MRI-compatible Ruby release or complete Ruby standard
library. The checked-in reference inventory covers all 3,810 vendored
RubySpec files, not a fully executed suite. FEATURES.txt lists 34 registered
requireable names, including aliases. See headstone/Lazuli/README.md and
docs/ for exact behavior, capabilities and limitations.
