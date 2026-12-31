# Host-owned interop lifetimes

`lifetimes.h` is an additive native embedding API. `mlvm_interop_run` accepts
the same catalog names, payloads, options, and result envelopes as
`mlvm_ilkern_run`, plus an explicit host-owned context. No process-global
event loop, plugin registry, or loader authority is created. The existing
context-free entry point remains unchanged.

## Async bridge

Create a context with a finite limit, then register trusted native callbacks
with `mlvm_interop_register_task`. `schedule_task` accepts
`{"task":"registered.name","input":...}` and returns a context-local future
record. `adapt_future` accepts that record as `future`; it polls by default,
or waits at most `wait_ms` (up to 60000 ms). Results are owned copies, and
multiple adaptations observe the same terminal result.

Foreign runtimes can create a pending promise with
`mlvm_interop_make_promise` and settle it with
`mlvm_interop_resolve_promise`, or deliver `propagate_error` or
`propagate_cancel` through `mlvm_interop_run`. Errors are objects with
nonempty `code` and `message`. Propagating the same terminal state twice is
a no-op; an attempt to replace another terminal state fails. Cancelled queued
work is discarded; running work gets a cooperative cancellation flag. The
context cannot undo its side effects and waits for callbacks during shutdown.
Forget a terminal future explicitly to release a bounded future slot. Callers
must serialize context destruction against other calls.

The mailbox is an actual MLVM Plaid actor and processes host callbacks
serially. An actor callback cannot wait for an unfinished future on its own
loop, or destroy the context. Callback data remains borrowed until context
destruction. Tasks return owned MLVM values; callbacks must not return their
borrowed input. A native callback is trusted in-process code.

## Native plugins

With `MLVM_HAVE_INTEROP_PLUGINS`, the implementation uses Tourchstone dynload
and SequentIR's documented `seq_extension_v1` descriptor and runtime. Host
authorization takes an absolute path, an ABI/features/version host manifest,
and a plugin manifest with `abi: "sequentir-extension-v1"`, `name`,
`versions`, optional `features`/`requires`, and a nonempty `entrypoints`
array. Authorization must be performed through the native host API, not a
catalog payload. It does **not** load or execute the library. It is the
host's responsibility to trust the file, dependencies, and loader environment
and keep the authorized file immutable; inspection and native loading are
separate operations, not an atomic file identity check. Native library
constructors and the descriptor query are arbitrary in-process code.

Only an authorized name can be loaded. The provider inspects the image,
requires a compatible native image and a directly defined query function,
loads locally with eager resolution, checks the query's runtime address,
checks descriptor identity/version/size and copies only manifest-declared
exports to a fresh SequentIR context. Initializer failure finalizes partially
initialized state using the provider's contract. The context includes its usual
SequentIR stdlib for use by trusted plugin code; external entrypoint lookup
never exposes those ambient names. Bindings are context-local records, not
function pointers. Host invocation accepts SequentIR string input and returns
bytes. Unload removes entries and finalizes before releasing the library;
bindings from an unloaded or different context fail, including after reload.
Context teardown unloads remaining plugins. Lifecycle and invocation
callbacks cannot reenter plugin dispatch.

Without both optional providers, the plugin lifecycle returns an
`unimplemented-operation` diagnostic. Capability negotiation remains available
without loading. The separate host-owned entry point does not change or
serialize Extens1bl's native callback interface.

## Standalone verification

`verify_lifetimes.cmake` is an isolated Unix Makefiles integration fixture.
Copy it to a temporary directory as `CMakeLists.txt`, configure it with
`-DMLVM_SOURCE_ROOT=/path/to/libstone`, build, and run CTest. The provider
fixture imports SequentIR and Tourchstone from the same checkout. If the
SequentIR cereal dependency is absent, its regular build must first be made
available; the test does not download dependencies.
