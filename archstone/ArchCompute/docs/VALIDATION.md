# Parser validation

The opt-in `archcompute_parser_fuzz` target requires Clang with the compiler-rt
libFuzzer, AddressSanitizer and UndefinedBehaviorSanitizer runtimes. It builds
the production parser source directly with coverage and sanitizer
instrumentation. The option defaults to `OFF` and does not change the SDK
library or CTest suite.

Run this smoke test from the repository root. libFuzzer extends the corpus
directory, so use a separate copy of the input examples:

```sh
build=$(mktemp -d "${TMPDIR:-/tmp}/archcompute-parser-validation.XXXXXX")
cmake -S archstone/ArchCompute -B "$build" \
  -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DBUILD_TESTING=OFF -DARCHCOMPUTE_BUILD_PARSER_FUZZER=ON
cmake --build "$build" --target archcompute_parser_fuzz -j 2
mkdir "$build/corpus"
cp archstone/ArchCompute/examples/*.acir \
  archstone/ArchCompute/specs/*.computeml "$build/corpus/"
cat > "$build/corpus/device-v2.computeml" <<'EOF'
computeml 2
id example
bus pci
coherence noncoherent
firmware fw1
power managed
reset function
dma_alignment 64
dma_max_bytes 4096
events true
interrupts false
register control 0 256 4
register doorbell 256 4 4
packet submit 64 16
queue main control submit 32
EOF
"$build/archcompute_parser_fuzz" -seed=12345 -runs=20000 -max_len=4096 "$build/corpus"
```

The harness checks that an accepted ComputeIR program can be formatted and
reparsed with the same nodes, dependencies and outputs. For ComputeML 1
resource descriptors and ComputeML 2 device metadata, it checks that
formatting is stable across a parse/format round trip. A rejected input is
normal; rejection of a formatted round-trip result fails the harness.

On Linux x86-64 (kernel 7.3.11-2-omarchy, Intel Core i5-4460) with Clang 23.1.5
and CMake 4.5.1, the command completed 20,000 runs from six seed files in five
seconds without sanitizer diagnostics or round-trip failures. The run used
repository base `d0e15760d3cc8348b2bfe553b55bd80ae36b057a` with the parser
validation changes. This smoke test does not exercise maximum-sized input,
program execution, device access or the IPC wire format.
