# MLVM tutorial

The examples below start in the repository root. See [BUILD.md](BUILD.md) for
compiler requirements and installation.

## Compile a program with MLVM

```sh
cmake -S novostone/MLVM -B build/mlvm -DBUILD_TESTING=ON
cmake --build build/mlvm --parallel

cat > build/mlvm/example.lua <<'EOF'
local subtotal: Int64 = 20
local function adjust(n)
    if n > 0 then return subtotal + n end
    return 0
end
return adjust(22)
EOF

build/mlvm/mlvm compile build/mlvm/example.lua -o build/mlvm/example.mlvm
build/mlvm/mlvm verify build/mlvm/example.mlvm
build/mlvm/mlvm run build/mlvm/example.mlvm
```

The returned integer is `42`. `compile` parses through CCAMR and writes a
serialized semantic IR artifact. `verify` reopens it and checks it. `run`
reopens the artifact, lowers verified semantic IR to bytecode, and executes it
in a fresh CCAMR state.

## Scaffold and run an Xtl project

With Xtl's `xtlsh` and `ildump` on `PATH`, or set through `MLVM_XTLSH` and
`MLVM_ILDUMP` in the environment:

```sh
build/mlvm/mlvm xtl init build/mlvm/demo-xtl Example::Demo 1.0
build/mlvm/mlvm xtl run build/mlvm/demo-xtl
build/mlvm/mlvm xtl build build/mlvm/demo-xtl -o build/mlvm/demo.il
build/mlvm/mlvm xtl package build/mlvm/demo-xtl -o build/mlvm/demo-package
```

`run` prints `42`. The generated `mlvm.xtl` file identifies the project and
Tcl package. `build` writes an IL listing for inspection, while `run` executes
`main.tcl`. The output package directory contains `pkgIndex.tcl` and
`package.tcl` and can be added to Tcl or Xtl's `auto_path`.

For embedding, use `<MLVM/ir/ir.h>` and link `MLVM::ir`. `mlvm_ir_run()`
accepts borrowed inputs and returns an owned result with `status`, `value` and
`diagnostics`; release it with `mlvm_k_free()`. For `parse`, `lower` and
`deserialize`, pass the address of a null `mlvm_ir_module *` to receive the new
handle on success. Release handles with `mlvm_ir_free()`. Use `serialize` to
exchange semantic IR, and `project` to inspect the level or instructions.

## Give the program another syntax

[`examples/sexpr_compile.cpp`](examples/sexpr_compile.cpp) uses Firestone
LibDSL's language synthesizer to parse S-expressions and expand `twice` into a
multiplication. Its lowering visitor prints CCAMR source or a VMWeave tape.

```sh
expr='(+ (twice (- 25 6)) (* -2 -2))'
build/mlvm/mlvm_sexpr_compile --lua "$expr" > build/mlvm/expression.lua
build/mlvm/mlvm compile build/mlvm/expression.lua -o build/mlvm/expression.mlvm
build/mlvm/mlvm run build/mlvm/expression.mlvm
```

The resulting CCAMR source is `return ((2 * (25 - 6)) + (-2 * -2))`, which
evaluates to `42`. The example accepts signed 64-bit decimal literals, binary
`+`, `-`, and `*`, and unary `twice`.

## Run a generated stack VM

Build the real Limestone generator and generate the C runtime for the same
arithmetic language:

```sh
cmake -S limestone -B build/limestone -DLIMESTONE_BUILD_TOOLS=ON
cmake --build build/limestone --target vmweave-cli --parallel

examples=novostone/MLVM/examples
out=build/mlvm/arithmetic-vm
build/limestone/vmweave/vmweave-cli --generate -o "$out" "$examples/arithmetic_vm.lua"
cc -std=c99 -I "$out" "$out/ArithmeticVM.c" "$examples/arithmetic_vm.c" -o "$out/run"
build/mlvm/mlvm_sexpr_compile --tape "$expr" > "$out/expression.tape"
"$out/run" "$(cat "$out/expression.tape")"
```

This prints `42`. The tape contains pushes in evaluation order followed by
`SUB`, `MUL`, `ADD` and `HALT` at the points where the operations execute.
VMWeave produces `ArithmeticVM.stk00` as well as C; using that file as the input
to `--generate` reproduces the same runtime. This VM uses checked signed
arithmetic, so overflowing intermediate results trap. The CCAMR source takes
Lua's integer arithmetic semantics instead; compare the two paths on programs
whose intermediate results fit in a signed cell.

To register this test in a standalone MLVM build, configure with
`-DMLVM_VMWEAVE="$PWD/build/limestone/vmweave/vmweave-cli"` and run
`ctest --test-dir build/mlvm -R '^mlvm_libdsl_' --output-on-failure`.

## Emit, link and execute an AMD64 ELF object

`mlvm_emit_amd64` requires the Sandstone assembler with built-in DSymspec
profiles. If you have an installed Sandstone package, use its prefix below. To
build just the assembler from this checkout:

```sh
cmake -S sandstone -B build/sandstone -DSANDSTONE_BUILD_TOOLS=ON \
  -DSANDSTONE_BUILD_COMPILER=OFF -DSANDSTONE_BUILD_ARCHML=OFF \
  -DSANDSTONE_BUILD_SANDSLAB=OFF
cmake --build build/sandstone --target sandstone-as --parallel
cmake --install build/sandstone --prefix "$PWD/build/sandstone-prefix"
cmake -S novostone/MLVM -B build/mlvm -DBUILD_TESTING=ON \
  -DMLVM_WITH_SANDSTONE=ON -DCMAKE_PREFIX_PATH="$PWD/build/sandstone-prefix"
cmake --build build/mlvm --target mlvm_emit_amd64 --parallel
```

The [C source](examples/emit_amd64.c) calls `bekern.codegen.binary_encoding`
with `operation = build_binary`, `target = amd64`, `format = elf` and assembly
text. The BEKERN result owns a byte array generated by Sandstone.

On an AMD64 Linux host:

```sh
build/mlvm/mlvm_emit_amd64 build/mlvm/sum.o
readelf -h -r build/mlvm/sum.o
cc -std=c11 -Wl,-z,noexecstack novostone/MLVM/examples/call_amd64.c \
  build/mlvm/sum.o -o build/mlvm/call_sum
build/mlvm/call_sum
```

The object uses the System V calling convention to add the two arguments in
`rdi` and `rsi`. Its tail jump targets `mlvm_demo_adjust`, which is defined in
the C caller. The host linker resolves the object's external `R_X86_64_PLT32`
relocation. The executable returns success after checking two calls, including
one with a negative argument.

## Render a vector example

```sh
build/mlvm/mlvm_graphics_render cpu build/mlvm/vector.ppm
build/mlvm/mlvm_graphics_render compute build/mlvm/vector-compute.ppm
cmp build/mlvm/vector.ppm build/mlvm/vector-compute.ppm
```

The CPU renderer produces identical pixels for the checked CPU raster plan and
the compute-shaped plan executed by the CPU reference implementation.

## Try profile-guided block placement

```sh
ctest --test-dir build/mlvm -R '^mlvm_pgo$' --output-on-failure
```

In [`tests/pgo_test.cpp`](tests/pgo_test.cpp), `test_hot_diamond` passes the
same named CFG to `mlvm_pgo_place()` with two different profiles. The first
profile weights the `hot` edge more heavily; the second favors `cold`.
The first placement improves weighted adjacency from 100 to 160, and
the fixture's independent evaluator checks the return value along each
branch. To supply your own edge counts, link `MLVM::ilkern` and see
[`optimization/pgo.h`](optimization/pgo.h) for the versioned profile schema.

On AMD64 Linux with the Sandstone SDK enabled, build the end-to-end example:

```sh
cmake --build build/mlvm --target mlvm_pgo_amd64
ctest --test-dir build/mlvm -R '^mlvm_pgo_amd64_run$' --output-on-failure
```

[`examples/pgo_amd64.cpp`](examples/pgo_amd64.cpp) trains the explicit CFG on
two sets of arguments, merges the resulting profiles, then calls
[`mlvm_pgo_compile_amd64()`](optimization/pgo_pipeline.h) to produce
`baseline.o` with zero edge counts and `optimized.o` with the merged counts.
The test links both objects against the same C caller and checks every native
result against the reference evaluator. The optimized layout has two
fallthrough edges and one unconditional jump, compared with one fallthrough
and two unconditional jumps in the baseline.
