# Moonpie - Lua 5.4 AOT Compiler

Moonpie is a header-only C++ implementation of Lua 5.4 that uses ahead-of-time (AOT) compilation instead of a traditional VM. It combines template metaprogramming, JIT compilation via Xbyak, and a sophisticated toolchain built on modern C++ libraries to create a high-performance embedded scripting solution.

## Features

- **AOT Compilation**: Compile Lua scripts to native machine code
- **Header-Only Library**: Easy integration into C++ projects
- **Modern C++20**: Leverages latest language features
- **Template Metaprogramming**: Compile-time optimizations
- **REPL**: Interactive Lua environment
- **Stencil System**: Pre-compiled C code injection for FFI
- **Project Management**: Ayda tool for build orchestration

## Quick Start

### Building

```bash
mkdir -p build && cd build
cmake ..
make
```

### Running

```bash
# Interactive REPL
./build/moonpie-cli

# Execute Lua code
./build/moonpie-cli -e "local x = 2 + 3"

# Run a script
./build/moonpie-cli examples/hello.lua

# Show AST
./build/moonpie-cli -e "local x = 2 + 3" --ast

# Compile to native image
./build/moonpie-cli -c -o output.bin script.lua
```

### Testing

```bash
cd build
ctest --output-on-failure
```

## Architecture

### Core Components

- **Static Tree**: Compile-time AST using template metaprogramming
- **PaperMoon**: AST walker and transformation substrate
- **Xbyak Engine**: JIT/AOT code generation backend
- **Stencil System**: Pre-compiled C code for FFI operations
- **Runtime VM**: Interpreter for supported Lua subset

### Toolchain

1. **moonpie-cli**: Main CLI and REPL
2. **ayda**: Project management and build orchestration
3. **moonpie-igen**: MIL (Moonpie IDL) interface generator

## Library Stack

Moonpie leverages modern C++ libraries:

- **PEGTL**: Parsing Expression Grammar for Lua syntax
- **Brigand**: Template metaprogramming
- **Xbyak**: x86/x64 JIT assembler
- **ELFIO**: ELF file manipulation for stencils
- **frozen**: Compile-time hash maps
- **refl-cpp**: Reflection for FFI bindings
- **magic_enum**: Enum reflection
- **simdjson**: Fast JSON parsing

## Current Status

Moonpie is approximately **60-70% complete** based on the five-stage implementation plan:

- ✅ Stage 1: Lua 5.4 Frontend (Partial - basic expressions and locals)
- ✅ Stage 2: Semantic Analysis (Partial - basic validation and constant folding)
- ✅ Stage 3: AOT/Stencils (Bootstrap - constant-replay mode)
- 🚧 Stage 4: Libraries/Toolchain (In Progress - CLI complete, libraries pending)
- ⚠️ Stage 5: Documentation/Testing (Partial - 90% tests passing)

### What Works

- Parsing Lua subset (locals, literals, expressions, calls)
- Semantic analysis and constant folding
- Runtime execution of supported subset
- Native image compilation (bootstrap mode)
- CLI with REPL
- 18/20 tests passing

### What's Missing

- Full Lua 5.4 grammar (control flow, functions, tables)
- Lua standard libraries
- Sandboxed mode
- Full AOT execution (currently constant-replay)
- Comprehensive documentation

## Usage Examples

### Basic Execution

```lua
-- hello.lua
local x = 10
local y = 32
local sum = x + y
```

```bash
./build/moonpie-cli hello.lua
```

### AST Visualization

```bash
./build/moonpie-cli -e "local x = 2 + 3" --ast
```

Output:
```
AST:
- Program
  - LocalDeclaration
    - Identifier (x)
    - BinaryExpression
      - NumberLiteral (2)
      - NumberLiteral (3)
```

### Interactive REPL

```bash
./build/moonpie-cli
>>> local x = 42
>>> exit
```

## Documentation

- `AGENTS.md`: Comprehensive architecture and library documentation
- `COMPLETION_PLAN.md`: Five-stage implementation roadmap
- `PROGRESS_REPORT.md`: Detailed progress tracking
- `IMPLEMENTATION_SUMMARY.md`: Current status and next steps
- `lua-5.4-docs.txt`: Lua 5.4 reference documentation

## Contributing

Moonpie follows the five-stage completion plan outlined in `COMPLETION_PLAN.md`. Priority areas:

1. Expand parser for full Lua 5.4 grammar
2. Implement nested scopes and closures
3. Add Lua standard libraries
4. Complete AOT execution path
5. Enhance documentation and examples

## License

See `LICENSE` file for details.

## References

- Lua 5.4 Reference Manual: https://www.lua.org/manual/5.4/
- PEGTL: https://github.com/taocpp/PEGTL
- Xbyak: https://github.com/herumi/xbyak
- Brigand: https://github.com/edouarda/brigand

---

**Note**: Moonpie is a work in progress. The current implementation supports a subset of Lua 5.4 and is suitable for experimentation and development. Production use should wait for completion of the five-stage plan.
