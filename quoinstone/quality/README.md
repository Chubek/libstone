# Isolated quality tools

These tools do not change the build or install anything outside a temporary
directory. They require Python 3, CMake and an already-built modern CMake tree.
Run from the repository root:

```sh
cmake -S quoinstone -B /tmp/opencode/quoinstone-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/opencode/quoinstone-build -j4
ctest --test-dir /tmp/opencode/quoinstone-build --output-on-failure
TMPDIR=/tmp/opencode python3 quoinstone/quality/release_smoke.py /tmp/opencode/quoinstone-build
python3 quoinstone/quality/benchmark.py /tmp/opencode/quoinstone-build/quoinlatex \
  quoinstone/examples/document-demo.tex --format html --warmup 1 --runs 10
```

The release smoke installs into a disposable prefix, configures and builds an
external consumer of the installed CMake targets and headers, executes it, and
checks the CLI aliases. It is not a full release certification. Legacy builds
do not install the same aliases and are outside its scope.

The benchmark launches a fresh process for every sample; it includes startup,
input reading and output capture. JSON includes each elapsed time, input/output
sizes and digests, and platform information. It is not a throughput or memory
benchmark; compare results only on equivalent builds and environments. A
successful run with differing output hashes reports nondeterminism, not failure.
For PDF and PS, runtime font libraries and fonts are also required.

For integration, the principal may register the release smoke as a separate
CTest after build/install targets are available, and add an opt-in benchmark
target; neither should make benchmark timings a pass/fail threshold. Existing
`quoinstone.formats` already conditionally checks PDF with Poppler and PS with
Ghostscript; missing optional validators should not be mistaken for passes.
