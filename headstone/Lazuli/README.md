# Lazuli

Lazuli is an independently implemented Ruby 3.3-targeting language frontend,
bytecode VM, and optionally native compiler in **C++20**, designed for
embedding. It is not a wrapper around MRI, Shiba30 or a Ruby subprocess.

The VM and the included library profiles are header-only. The ordinary CLI
uses REPLGen/TTyPack/ZethaDB as header dependencies; the native CLI links
the actual optional MLVM backend libraries. No MRI library is needed by
either execution path.

## Architecture

```text
 Amalgam8 .am8 specifications
   │  native metadata/runtime composition and REPLGen
   ├──► generated keyword/operator tables
   ├──► generated standard-library installer pipeline
   └──► generated CLI launcher
                 │
 Ruby source ─► contextual lexer ─► Pratt/recursive-descent AST
                                    │
                          ┌─────────┴─────────────┐
                          ▼                       ▼
                  bytecode compiler        typed scalar lowering
                          │               MLVM ILKERN verification
                    stack/control                  │
                      verifier             MLVM BEKERN AMD64
                          │                   instruction encoder
                persistent object VM               │
                 native SDK methods            W^X code/ELF
                 BigInt / libraries
                          │
                        REPLGen
```

The normal VM path performs dynamic Ruby dispatch; the MLVM path proves a
separate **closed scalar** profile and rejects unsupported operations before
machine code generation. It is not a general optimizing Ruby JIT. See
[MLVM native compiler](docs/native.md).

### Why Amalgam8

Amalgam8 is part of the construction system, not just a final bundler.
`amalgam8/Metadata.am8` describes the Ruby frontend's live keyword/precedence
tables. `amalgam8/Runtime.am8` composes the actual core and standard-library
installers. `amalgam8/LazuliCLI.am8` uses Amalgam8's REPLGen native form to
generate the CLI and adapter entrypoint. The final VM distribution is produced
by the actual Amalgam8 include-graph amalgamator, including Firestone's
arbitrary-precision BigInt implementation. The generated inputs are checked
for exact reproducibility. See [generation and packaging](amalgam8/README.md).

## Build

From `headstone/Lazuli`:

```sh
make                         # build/lazuli and build/dist/Lazuli.hpp
make check                   # source-level, embedding, standalone and PTY tests
make inventory               # inventory repository RubySpec reference
make regen                   # regenerate checked-in metadata/runtime declarations
build/lazuli --features
build/lazuli -e 'puts 2**100'
build/lazuli --repl
make ilazuli                 # build the standalone interactive console
build/ilazuli
```

The standalone [`ilazuli` console](repl/README.md) adds Lazuli-specific
inspection, compilation and pane-management directives to REPLGen. It can
also be built and installed with the independent CMake option
`-DLAZULI_BUILD_ILAZULI=ON`.

The standalone CMake SDK is also available:

```sh
cmake -S . -B build-cmake -DLAZULI_BUILD_TOOLS=ON
cmake --build build-cmake
cmake --install build-cmake --prefix /your/prefix
```

For CMake consumers use `find_package(Lazuli CONFIG REQUIRED)` and
`target_link_libraries(your_target PRIVATE Headstone::Lazuli)`. CMake's
`HEADSTONE_BUILD_LAZULI` option enables the SDK in the repository Headstone
build without making the CLI or tests mandatory. The default Make build
remains independent of CMake.

### Native compilation

```sh
make mlvm
make native
build/lazuli-native --native -e 'def twice(x); x*2; end; twice(21)'
build/lazuli-native --emit-native answer.o -e '6*7'
```

Or supply explicit MLVM and Extens1bl library paths via `MLVM_LIBS`. On x86-64 POSIX
the actual result can execute in W^X mapped pages, or the emitted ELF
relocatable can be linked with a C caller of `lazuli_entry`. No silent VM
fallback is called native. Use `--emit-mlvm` for inspectable checked IR.

## Embedding

Include the generated single header `Lazuli.hpp` in a C++20 consumer:

```cpp
#include "Lazuli.hpp"
#include <iostream>

int main() {
    lazuli::Options options;
    options.output = [](std::string_view text) { std::cout << text; };
    lazuli::Session ruby(options);
    auto result = ruby.eval("x = 21; x*2");
    if (!result.ok()) return 1;
    std::cout << result.value.inspect() << '\n';
}
```

For split development headers use `<lazuli/lazuli.hpp>` with
`-Iinclude -I../../firestone/libbignum`. Every session owns its registry,
local and global environment, class definitions, heap and limits. `Registry`
registers trusted native methods, feature loaders and constants; use an
explicit option set to grant host capabilities. `lazuli_c.h` provides a
versioned C11 facade when a single C++ translation unit defines
`LAZULI_C_IMPLEMENTATION`; result views are borrowed from the session until
the next evaluation or destruction. C consumers cannot compile a C++20 VM
using a C compiler alone.

### Source directives

Lazuli recognizes CCAMR-style metadata inside Ruby line comments:

```ruby
# {!feature}
# {!configure#cache:"memory"}
# {!configure#cache:(local, fast, "memory")}
```

`--directives` lists the annotations without running the script. The C++ SDK
lets the host assign semantics by registering handlers in `Options::directives`.
Lazuli calls matching handlers in source order after bytecode verification and
before the source runs. Unknown names are inert; annotations do not confer host
capabilities. This facility is separate from the REPL's `@:` commands.
See the [SDK guide](SDK/README.md) for a runnable example.

## Runtime profile

Implemented and tested in the supported profile:

- lexical scopes and persistent top-level locals, Ruby command/receiver calls,
  safe-navigation calls and assignments, blocks, lambdas, optional and rest
  positional arguments, splats, classes,
  modules, method visibility, inheritance, include/prepend/extend, singleton
  class methods, return/break/next and begin/rescue/else/ensure;
- arbitrary-precision integers via Firestone, Float, UTF-8 string operations,
  Array/Hash/Range/Symbol/Regexp and bounded MatchData; Exact Rational,
  selected Complex operations and object identity/collection behavior;
- verified bytecode and bounded VM execution, cooperative cancellation,
  output and source limits, per-VM allocation accounting, conservative
  cycle collection for visible object graphs, and explicit closure scope
  teardown. This is not a full tracing MRI GC and opaque host payloads
  may remain conservatively rooted;
- CLI syntax checking, AST and disassembly, native IR/ELF/raw output,
  ARGV, explicit library load paths and capability policy;
- persistent interactive REPLGen adapter with parser-aware multiline input,
  completion, highlighting, AST selection, tabs/splits, directives/plugins,
  ZethaDB suggestions and cancellation. The Ruby directive prefix is
  `@:` (e.g. `@:help`, `@:inspect`, `@:quit`), so `@ivar` and
  `@@cvar` remain valid Ruby.

### Standard library

Use `build/lazuli --features` to enumerate the **actually registered**
requireable features. The initial implementation includes profiles of
Base64, Digest, JSON, CSV, Shellwords, CGI, URI, Abbrev, Set, Prime, Math,
StringIO, Date, Time, Pathname, FileUtils and SecureRandom, plus Matrix/Vector,
OpenStruct, OptionParser, PP, Benchmark, Logger, StringScanner, IPAddr,
ERB, File/IO/Dir, read-only ENV, Tempfile and Tmpdir. These are implementations
with specific supported APIs, not placeholder names.

See [base library profiles](docs/stdlib.md),
[services](docs/stdlib_services.md) and [additional profiles](docs/stdlib_extra.md).
File, IO and temporary resource APIs are POSIX-oriented and require explicit
filesystem capability; ENV reads require Environment. Host policies are not
an OS sandbox, and blocking native operations cannot always be interrupted.

### Loading Ruby files

`require` loads a registered feature or a Ruby source file and returns `true`
on the first successful load and `false` on repeated or circular requests.
`require_relative` resolves Ruby source relative to the file containing the
call. `load` runs the specified Ruby source on each call.

Filesystem loading requires `Options::capabilities` to include Filesystem
(`--allow-filesystem` on the CLI). Authorized roots come from
`Options::load_paths` (`-I`) and the directory of a host-named entry script.
Ruby may reorder `$LOAD_PATH` within those roots. When embedding, pass a
trusted filename to `Session::eval` if the entry script needs a source-relative
load root. Native extension files and `load` with a wrapping argument are
outside this profile.

## Reference and conformance boundary

The vendored `.aux/sources-of-truth/ruby/spec` tree at commit
`02fb32a743268187253628c57ee56b65aa02f54c` contains 3,810 spec files
(80 language, 2,112 core, 1,524 library, 32 command-line, 49 optional,
13 security). RubySpec's own README targets Ruby 3.3 and newer.
`docs/ruby-reference-inventory.json` records the exact reference tree and
library/class inventory; `tools/reference_inventory.py --verify
docs/ruby-reference-inventory.json` checks it. An inventory count is not
a passing test count.

Lazuli is an initial implementation, **not an MRI-compatible full port**.
The tests include independent MRI 3.3 behavioral comparisons plus direct
VM, frontend, core, standard-library, native, PTY and relocation tests.
The MSpec harness and the entire 3,810-file RubySpec suite are not executed.
Known gaps include keyword parameters/forwarding, multiple assignment,
for/alias/undef/defined?, pattern matching, arbitrary
eigenclasses, full Unicode/encoding and coercion behavior, advanced
Onigmo-compatible regular expressions, blockless Enumerator behavior,
full reflection and Binding, complete stdlib APIs, native extensions,
gems, threads/fibers, network/TLS, YAML/Psych, zlib, and general dynamic
Ruby native compilation. Unsupported forms/features report errors rather
than silently returning plausible results.
