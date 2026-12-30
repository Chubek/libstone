# Lazuli and Amalgam8

Lazuli's VM is a C++20 header-only library. Its builder consumes the actual
Amalgam8 compiler SDK, not a string-concatenation approximation:

1. `Metadata.am8` describes the Ruby lexical keyword set, infix operators,
   associativity and version information. The Lazuli-specific native form
   validates and lowers these declarations into a C++ header. The lexer and
   Pratt parser consume this generated data; it is a checked-in reproducible
   artifact for consumers who never run a generator.
2. `Runtime.am8` declares the actual runtime installer pipeline, lowered by a
   second native form into a type-checked composition of core, numeric, stdlib,
   service, extra and host IO registries. `make_registry()` executes this
   generated pipeline; installers remain independently testable.
3. `LazuliCLI.am8` invokes Amalgam8's installed REPLGen native form and
   emits the real C++ program entrypoint. The adapter exposes parser spans,
   structural editor data, persistent interpreter state, completion and
   cooperative cancellation. The Ruby shell uses `@:` as its directive
   prefix, so `@ivar` and `@@cvar` remain Ruby syntax. For example,
   `@:help`, `@:inspect`, `@:debug locals` and `@:quit`.
4. `make dist` runs Amalgam8's include-graph amalgamator, including the actual
   Firestone BigInt dependency, to produce `build/dist/Lazuli.hpp`. The output
   is a VM-only distribution: no Amalgam8, REPLGen, Shiba30, MLVM or MRI
   runtime linkage is required. The optional CLI/runtime adapter and native
   backend are intentionally separate headers.
5. `make check-generated` regenerates metadata/runtime composition and exports AMIR in the build
   directory, verifies exact source identity, rejects invalid metadata and
   tests the generated REPLGen options.

## Commands

From `headstone/Lazuli`:

```sh
make                         # build/lazuli and build/dist/Lazuli.hpp
make check
make regen                   # update checked-in generated.hpp after spec edit
make inventory               # enumerate vendored Ruby spec files, not execution

build/lazuli --features
build/lazuli -e 'puts 6 * 7'
build/lazuli -c example.rb
build/lazuli --ast -e 'x = 6 * 7'
build/lazuli --bytecode -e 'x = 6 * 7'
build/lazuli --plain --no-history
build/lazuli --emit-mlvm output.mlvm -e '6 * 7'
```

`--repl` forwards remaining options to REPLGen. A Ruby directive is a separate,
restricted interpreter receiving `repl_args` as data, not concatenated source:

```sh
printf 'repl_args\n' > echo.rb
build/lazuli --repl --plain --directive ruby echo echo.rb
# Select @:echo hello at the prompt.
```

Native MLVM compilation is an opt-in linked tool capability, not a requirement
of the header-only Ruby VM. Build only the real ILKERN and BEKERN archives:

```sh
make mlvm                    # CMake configured with ISL/Sandstone disabled
make native                  # build/lazuli-native
make check-native
build/lazuli-native --native -e '6 * 7'
build/lazuli-native --emit-native result.o -e '6 * 7'
```

Existing static archives can be supplied explicitly via
`make native MLVM_LIBS='/absolute/libmlvm_ilkern.a /absolute/libmlvm_bekern.a'`.
The native backend admits only its proven closed scalar subset. Dynamic Ruby
programs use the VM; unsupported native compilation is reported, not silently
delegated to an interpreter under a native label.

By default host I/O capabilities are disabled for Ruby code. Each explicitly
granted CLI capability applies only to the launched interpreter. Opening the
source file specified by the user is a CLI operation, distinct from Ruby's
File/Process capabilities. No capability flag constitutes a process sandbox.
