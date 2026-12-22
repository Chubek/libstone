# Architecture
`src/frontend` parses Tcl commands into the syntax types in `include/xtl.h`. `src/runtime` implements substitutions, scope, values, and commands. `src/interop` exposes the Tcl 9 embedding API in `include/tcl.h` and hosts the optional FFI (`XTL_USE_FFI=ON`), which uses the native loader via Dynalo and makes calls via dyncall. FFI is enabled by default on Unix builds with supported vendored dyncall targets; it can still be disabled explicitly. `src/compiler` parses expressions and lowers scripts to IL; `src/il` owns the representation, validation, optimization, and printing. `src/vm` executes verified units.

`src/ir/channel.c` represents the steps of a channel copy as an IR program.
`src/ir/transform.c` lowers a verified program to a resumable state machine;
both synchronous and asynchronous channel copies execute it. The channel
runtime owns buffering, scheduling, completion callbacks, and cancellation.

`src/platform` is selected by CMake (`windows` on WIN32, otherwise `unix`) and currently exposes internal platform helpers for process initialization, path probing/normalization, and socket runtime setup. These helpers are implementation support only; Tcl-level `file` and blocking client `socket` commands are implemented on POSIX; server sockets, asynchronous connect and Windows parity remain open.

`Xtl_Eval` evaluates parsed commands directly. `Xtl_EvalIL` compiles and executes a one-shot IL unit; embedders can retain a unit with `Xtl_CompileScript` or `Xtl_CompileProc` and execute it with `Xtl_ExecUnit` or `Xtl_ExecProcUnit`. IL calls replay the runtime command evaluator. `ildump` prints units and `tcl2c` emits C source against `xtl.h`. The differential suite can compare results with a Tcl 9 `tclsh`, including a locally built checkout.

## Memory management (MemTKX)
`XTL_USE_MEMTKX=ON` (default) uses the bundled, header-only `third_party/memtkx`. `src/runtime/xtlmt_heap.cpp` backs `dt_*` allocations with a `MemTKX::FreeListAllocator` over a private arena and falls back to libc when the arena is full. The bridge exposes arena statistics and a `MarkSweepPlan` GC hook (`Xtl_MemStats` and `Xtl_GcCollect`). Tcl objects are reference counted. `-DXTL_USE_MEMTKX=OFF` uses libc directly.

## Scripting and projects

The native `xtl::dsl` package exposes Tria parsing and multistage Tcl command
prefixes. The installed library includes indexed packages for the script object
model, generators, local package installation and project task planning.
See [extensions and projects](extensions.md).
