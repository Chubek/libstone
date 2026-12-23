# Moonpie Progress Report

## Overview

Moonpie has a working bootstrap implementation across the core pipeline: parsing, AST construction, semantic analysis, constant folding, interpreter-style execution, native-image serialization/replay, stencil catalog loading, basic FFI scaffolding, and Ayda project tooling. The codebase is still a staged subset rather than a full Lua 5.4 implementation, but it is no longer just skeleton infrastructure: it builds, runs, and is covered by a broad staged unit test suite through Stage 18 plus post-stage stencil integration work.

## What Has Been Implemented

### 1. Build, packaging, and test harness

- The top-level CMake project configures and builds cleanly.
- A header-only `moonpie` target is exposed from `CMakeLists.txt:1`.
- Tool binaries currently build for:
  - `moonpie-igen` via `tools/moonpie_igen.cpp:1`
  - `ayda` via `tools/ayda.cpp:1`
- The test harness is substantial and registered in `tests/CMakeLists.txt:1`.
- Unit/stage coverage exists for parser, PaperMoon, runtime, codegen, stencils, and staged milestones through `tests/unit/test_stage18.cpp:1`.

### 2. AST and frontend foundation

- The AST in `include/moonpie/static_tree/ast.hpp:1` is no longer placeholder-only; it has owned nodes, source spans, parent/child links, and explicit node kinds.
- Implemented node kinds include:
  - `Program`
  - `LocalDeclaration`
  - `ExpressionStatement`
  - `Identifier`
  - `NilLiteral`
  - `BooleanLiteral`
  - `NumberLiteral`
  - `StringLiteral`
  - `BinaryExpression`
  - `UnaryExpression`
  - `GroupExpression`
  - `CallExpression`
- The PEGTL parser in `include/moonpie/parser/pegtl_parser_impl.hpp:1` is active for the supported subset.
- Current parser support includes:
  - local declarations
  - numeric, string, boolean, and nil literals
  - identifiers
  - grouping
  - unary `-` and `not`
  - binary arithmetic for `+`, `-`, `*`
  - logical operators `and`, `or`
  - comparisons `==`, `~=`, `<`, `<=`, `>`, `>=`
  - call expressions
  - expression statements restricted to call syntax
- Parser-side AST cloning has been reduced by moving to ownership transfer helpers during PEGTL node assembly.
- Source span tracking and parser diagnostics are preserved on the PEGTL path.

### 3. Semantic analysis and PaperMoon bootstrap

- `include/moonpie/papermoon/semantic_analysis.hpp:1` performs basic semantic validation over the current AST subset.
- Implemented checks include:
  - duplicate local declarations
  - missing identifiers or initializers
  - undeclared identifier usage
  - operand validation for arithmetic
  - type compatibility checks for equality and ordered comparison
  - traversal/validation of call expressions and expression statements
- `include/moonpie/papermoon/pass_manager.hpp:1` supports ordered pass execution and bootstrap constant folding.
- Constant folding has been expanded beyond literals to cover:
  - unary expressions
  - arithmetic expressions
  - logical expressions
  - equality and ordered comparisons
  - identifier-aware constant propagation across prior local bindings

### 4. Runtime execution

- `include/moonpie/runtime/vm.hpp:1` contains an interpreter-style runtime for the supported subset.
- `LuaValue` currently supports:
  - nil
  - boolean
  - number
  - string
- The runtime supports:
  - environment-backed local bindings
  - expression evaluation for literals, identifiers, unary expressions, grouped expressions, arithmetic, logical operations, and comparisons
  - Lua-style truthiness
  - Lua-style propagated result behavior for `and` / `or`
  - expression statements
- Runtime behavior for unsupported constructs is explicit rather than silent; for example, call execution is recognized but still rejected as not yet executable.

### 5. Native/codegen bootstrap

- `include/moonpie/codegen/xbyak_engine.hpp:1` provides a bootstrap native pipeline rather than a full native executor.
- Implemented pieces include:
  - `NativeImage`
  - image serialization/deserialization
  - constant-value evaluation for supported ASTs
  - simple machine-code payload storage
  - stencil embedding metadata
  - used-stencil tracking
- Native compilation currently works as constant replay over analyzed/folded expressions, including identifier-backed propagated expressions.
- This is sufficient for staged Ayda build coverage, but it is not yet real executable image mapping/invocation.

### 6. Stencils and interop scaffolding

- The stencil directory is populated and built via `stencils/CMakeLists.txt:1`.
- Implemented stencil source files include:
  - `stencils/custom_ops.c:1`
  - `stencils/dyncall.c:1`
  - `stencils/serialize.c:1`
  - `stencils/ffi-library.c:1`
  - `stencils/syscall.c:1`
  - `stencils/process.c:1`
- `include/moonpie/stencils/loader.hpp:1` supports stencil discovery/loading and builtin symbol metadata.
- `include/moonpie/interop/ffi.hpp:1` provides a bootstrap `FFIRegistry`.
- Current FFI support includes:
  - function registration
  - invocation
  - stencil availability checks
  - default placeholder/demo functions for arithmetic, HTTP-style, JSON-style, process, and syscall-like hooks
- This layer is still scaffold-grade: it validates integration wiring more than it provides full host interop.

### 7. Ayda and toolchain

- `include/moonpie/ayda/project.hpp:1` parses a bootstrap subset of `QaMR.yaml`.
- Supported manifest data includes:
  - project name/version
  - dependencies
  - batteries
  - PaperMoon passes
  - stencils
  - build compiler/optimization/flags
- Ayda functionality currently includes:
  - manifest parsing and summarization
  - battery discovery support
  - project initialization
  - bootstrap build integration with parser, semantic analysis, folding, codegen, and stencil reporting
- `moonpie-igen` provides minimal MIL parsing/code generation support.

## Current Assessment

### Implemented well enough to be considered working

- Build/test infrastructure
- Owned AST and source spans
- PEGTL parser for the current Lua subset
- Semantic validation for the current expression/local subset
- Constant folding and identifier propagation
- Interpreter execution for literals, identifiers, arithmetic, logic, and comparisons
- Native-image metadata and constant replay
- Stencil catalog plumbing and metadata round-tripping
- Ayda bootstrap workflows
- MIL/FFI/tooling scaffolding

### Implemented, but still bootstrap-level

- Runtime value system
- Semantic typing and scope handling
- Native code generation
- FFI integration
- Batteries
- Ayda dependency/build workflow
- Stencil execution

### Not yet implemented in the intended full design

- Full Lua 5.4 statement grammar
- Tables, functions, closures, coroutines, and upvalues
- Real function/call execution
- Real executable-memory-backed native invocation
- Real typed host interop and marshaling
- End-to-end battery-backed runtime features

## What Remains To Be Implemented

The remaining work groups naturally into three phases.

## Phase 1 — Complete The PEGTL Frontend And Statement Model

This phase should finish the parser transition and widen the frontend from expression-centric bootstrap parsing into structured Lua statement parsing.

### Needed work

- Extend `include/moonpie/parser/pegtl_parser_impl.hpp:1` for richer Lua 5.4 statements:
  - assignment statements
  - `return`
  - `do ... end`
  - `if / elseif / else / end`
  - loop forms
- Add AST nodes in `include/moonpie/static_tree/ast.hpp:1` for block-structured statements rather than continuing to encode everything as flat program children.
- Expand prefix-expression support:
  - indexing
  - field access
  - method-call syntax
  - richer chained call/index forms
- Keep reducing parser-side temporary state and ownership churn as grammar complexity grows.
- Deepen parser tests in `tests/unit/test_parser.cpp:1` to cover richer syntax and invalid forms from `lua-5.4-docs.txt`.

### Exit criteria

- PEGTL fully owns the supported frontend path.
- The AST can represent structured statements and blocks cleanly.
- Parser coverage moves beyond local declarations and call statements into real control-flow syntax.

## Phase 2 — Expand Semantics, Runtime, And Execution Model

This phase should make the parsed language executable in a meaningful Lua-like way.

### Needed work

- Add proper nested scope handling in semantic analysis.
- Introduce richer type/value reasoning for future value kinds beyond nil/boolean/number/string.
- Implement statement execution in `include/moonpie/runtime/vm.hpp:1` for:
  - assignment
  - returns
  - block execution
  - control flow
- Add function values, closures, call frames, and return semantics.
- Implement actual call execution for parsed call expressions.
- Add tables and related expression/runtime behavior.
- Expand PaperMoon passes to operate on the richer statement/function/table AST.

### Exit criteria

- The runtime executes a nontrivial Lua subset, not just local-expression programs.
- Semantic analysis understands nested scopes and function boundaries.
- Calls are executable rather than parse-only/runtime-rejected.

## Phase 3 — Replace Bootstrap Native/Interop Paths With Real Systems

This phase should turn the current metadata/scaffolding into durable native execution and practical host integration.

### Needed work

- Replace constant replay in `include/moonpie/codegen/xbyak_engine.hpp:1` with real executable-image mapping and invocation.
- Add executable memory management and durable image caching.
- Connect emitted native code to runtime/environment-backed values instead of only folded constants.
- Turn stencil metadata awareness into actual stencil execution.
- Replace placeholder FFI registration in `include/moonpie/interop/ffi.hpp:1` with:
  - typed marshaling
  - host symbol resolution
  - dynamic-call integration
- Move batteries from placeholder wrappers to real integrations.
- Deepen Ayda into a fuller build/package/dependency workflow with battery-aware artifacts and end-to-end execution paths.
- Add broader integration and end-to-end validation beyond the current staged unit focus.

### Exit criteria

- Native images are executable, cacheable build artifacts.
- FFI and stencils are used at runtime, not just tracked as metadata.
- Ayda can drive meaningful end-to-end project builds and execution flows.

## Recommended Immediate Next Step

The highest-value next step is to continue the current parser stage by implementing statement/block support in the PEGTL frontend: assignment statements, `return`, and `do ... end`, followed by `if` blocks. That work aligns with the latest recorded parser stage, the Lua 5.4 reference input in `lua-5.4-docs.txt:1`, and the current architectural bottleneck.

## Recent Updates (Stage 4 Progress)

### Moonpie CLI Executable

**Completed**: The main `moonpie-cli` executable has been implemented and is now building successfully.

**Location**: `tools/moonpie.cpp:1`

**Features**:
- Command-line argument parsing with support for:
  - `-e <code>` - Execute Lua code from command line
  - `-i` - Interactive REPL mode
  - `-c` - Compile to native image
  - `-o <file>` - Output file for compiled images
  - `--ast` - Display AST after parsing
  - `-v, --version` - Version information
  - `-h, --help` - Help message
- Script file execution
- Basic REPL (Read-Eval-Print Loop) using standard input
- AST visualization for debugging
- Integration with parser, semantic analyzer, constant folding, and runtime VM
- Native image compilation support via XbyakEngine

**Build Integration**: Added to `CMakeLists.txt:1` as `moonpie-cli` target to avoid naming conflict with the header-only `moonpie` library target.

**Testing**:
- `./build/moonpie-cli --version` - Works correctly
- `./build/moonpie-cli --help` - Displays usage information
- `./build/moonpie-cli -e "local x = 42"` - Executes successfully
- `./build/moonpie-cli -e "local x = 2 + 3" --ast` - Shows AST correctly

**Known Limitations**:
- REPL currently uses basic `std::getline` instead of linenoise for line editing
- No syntax highlighting or auto-completion in REPL yet
- Multiline input handling is basic

**Next Steps for Stage 4**:
1. Enhance REPL with linenoise integration for better user experience
2. Implement Lua standard library selection API
3. Add sandboxed mode configuration
4. Complete MIL parsing and code generation
5. Finish Ayda project management workflows
