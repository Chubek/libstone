# TraceML baseline audit

Baseline: LibStone `de4e2401edde52450892424525fa23e0c65b2d9a`. Scope:
`limestone/traceml`, its C/Python embedding entry points, the Limestone
pipeline, and the unit, install, and target fixtures that exercise them.

| Path | Executable behavior | Boundary at baseline |
| --- | --- | --- |
| `TraceSource.g`, `TraceSource.asdl`, `source.cpp` | Aurocks/ASDL-generated S-expression parser; converts offsets into line/column diagnostics. | One MiB and a nesting bound; parser calls serialize through a process-local mutex. |
| `traceml.cpp` | Explicit MetaKrivine argument and continuation stacks, lexical call-by-name closures, strict checked integer primitives, owning guard snapshots and recovery. | Events observe execution. They do not compile loop paths or execute as native code. Environment copying, graph verification, and trace-prefix snapshots have scaling costs. |
| `pipeline_adapter.cpp`, `limestone/limestone/target.cpp` | Closed constant/return lowering and a separately verified execution-event graph. The target fixture has a real native constant-return encoding. | The constant path executes source ahead of encoding. The event graph needs target implementations of checked operations and guards; it does not provide general closure code generation. |
| `cesk_theta.cpp` | Strict instruction-tape interpreter and hot-loop recorder. Installed portable traces execute prebound handlers against live state. | Fixed limits over dynamic containers; numeric closure handles alias integers; one recording attempt per backward header; no reclamation or native compilation. |
| `native.cpp`, `limestone/tests/traceml_native.cpp` | Owning adapter interface, runtime-call frame checks, and guard recovery. The Linux/AMD64 fixture calls an executable native trampoline. | The trampoline dispatches to the MetaKrivine runtime. Backend callbacks own the semantic contract. The fixture is separate from executable trace compilation. |
| `c99.cpp`, `runtime.c` | Emits immutable C99 operation tables; the pure-C library interprets them with lazy lexical arguments and checked integers. | Integer boundary, separate CESK runtime, per-invocation allocation arenas. |
| `limestone/limestone/traceml.{h,cpp}`, `limestone/bindings/limestone.i` | Existing source and native-adapter C interfaces, SWIG module for the Limestone C API. | No portable tape construction or versioned wire format exposed through this API. |

The C++ TraceML library links Limestone's foundation and Unisel; the parser
build uses Perl generators and the frontend’s mutex uses Threads. The generated
C99 deployment library has a standalone install component and no C++ link
dependency. MachineIR's separate D tooling does not implement the source
evaluator or the portable trace engine.

Baseline verification (Release, system C and C++ compilers):

```sh
cmake -S limestone -B build/traceml-release \
  -DCMAKE_BUILD_TYPE=Release -DLIMESTONE_BUILD_TESTS=ON
cmake --build build/traceml-release --target \
  traceml-cli limestone-cesk-theta-test limestone-traceml-test \
  limestone-traceml-c-api-test limestone-traceml-native-test
ctest --test-dir build/traceml-release -R traceml --output-on-failure
```

All five baseline tests passed: `traceml-cesk-theta`, `traceml-c99`, `traceml`,
`traceml-c-api`, and `traceml-native`. The last test verifies the runtime-call
bridge and recovery; it does not verify native trace execution.
