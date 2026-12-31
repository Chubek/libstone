# Native FFI capabilities

`mlvm_ilkern_run` remains a value-only interface and cannot receive native
handles. Use `MLVM/ffi/capabilities.h` and `mlvm_ffi_run` for the opt-in live
native operations. Link `MLVM::ffi_capabilities`, which is available when
`MLVM_WITH_FFI_CAPABILITIES` is enabled and CMake has the
`Tourchstone::dyninvoke` and `Tourchstone::dynload` targets.

1. Create a context and register a live `tdyn_library_t *` or a typed host
   callback. A library registration is borrowed: keep it open until the
   context and all its bindings have been destroyed.
2. Invoke `langsys.ffi.native_symbol/bind_address`,
   `langsys.ffi.callback_bridge/emit_trampoline`, or the
   `ilkern.ffi/bridge_callback` alias through `mlvm_ffi_run`. Supply a
   caller-chosen `resource_id` and the registered `library_id`/`callback_id`.
   Bindings also require `symbol` and accept an optional exact `version`.
3. Retrieve the native address with `mlvm_ffi_resource_address`; the result
   envelope contains only the resource ID. Never use an address from an
   untrusted string or integer as a capability.
4. Stop all closure invocations, retire published function pointers, and call
   `mlvm_ffi_resource_release`. Destroying the context returns `MLVM_FFI_BUSY`
   while resources remain live. Callback user data may optionally be owned
   by the context via a destructor; callback code and borrowed data must
   otherwise outlive the context.

The context is not internally synchronized. A callback runs on the invoking
thread and must not throw or unwind through the native ABI. Callers must
coordinate release with all threads which might use an obtained pointer.
The host remains responsible for ensuring that a resolved symbol's actual C
prototype matches its use; a symbol address is not proof of callability.

## Host runtime bridge

Register `enter`, `invoke`, and `leave` hooks plus a fixed sequence of MLVM
value kinds with `mlvm_ffi_context_register_runtime`. The runtime and its
userdata are borrowed for the life of the context. Hooks must not throw or
reenter context APIs. Only one runtime frame may be active per context.

Use the following operations on `langsys.ffi.callback_bridge` through
`mlvm_ffi_run`, in this order, on the same thread:

1. `enter_runtime`: `resource_id`, `runtime_id`. A successful host enter
   creates the frame. The enter hook must clean up its own failed attempts.
2. `marshal_callback`: `resource_id`, `arguments` (an array matching the
   registered kinds). Calls the host's actual invocation hook, validates its
   owned result, and returns it as `value`. A frame may be invoked once.
3. `leave_runtime`: `resource_id`. Calls the host leave hook once and
   invalidates the frame, even when leave reports an error.

An argument, invocation, or result validation failure automatically invokes
leave with `success=0`, invalidating the frame. Releasing an unused frame on
its entering thread also calls leave with `success=0`. Wrong-thread operations
and reentrant context calls are refused without detaching the owner thread.
`leave` must complete detachment even when it reports failure.

## Captured closures

Register a typed native `mlvm_ffi_captured_callback` with an optional receiver
type name; register receiver pointers separately with their exact type name.
The host owns the registered function, user pointer and receiver pointers.
Use `langsys.ffi.closure_conversion` through `mlvm_ffi_run`:

1. `capture_environment`: `resource_id`, `callback_id`, and `captures`, an
   array of at most 65,536 bytes. The bytes are copied into owned storage.
2. `adapt_receiver`: environment `resource_id` and `receiver_id`. The
   receiver's registered type must exactly match the callback's declared
   receiver type. Adaptation is refused while an entry is live.
3. `emit_entry`: a new `resource_id` and `environment_id`. Retrieve the
   executable function pointer with `mlvm_ffi_resource_address`; its C
   signature is the callback's registered scalar signature.
4. Quiesce every invocation, retire every published pointer, and release each
   entry with `mlvm_ffi_resource_release`. Then `release_environment` with
   the environment's `resource_id`. A live entry prevents environment
   release; released resource IDs are retired and cannot be reused.

The callback receives a borrowed view of the copied capture bytes and the
registered receiver for the duration of the call. Calling context APIs from
inside that callback is rejected. Native callback entry calls must not overlap
with other operations on the same context; no runtime attachment is implied.
As with any executable closure, using a previously obtained function pointer
after release is invalid and cannot be made safe by invalidating its ID.

## Loader-owned native unwind boundary

The optional `sysv-amd64-linux-itanium-v1` profile supports a single
precompiled cleanup boundary on Linux x86-64 with the Itanium C++ ABI and
the GCC-compatible system unwinder. It is not a general code emitter, JIT,
arbitrary unwind-table parser, or verifier for untrusted ELF. On a supported
build, CMake builds and installs `libmlvm_ffi_unwind_provider.so`. Load it
using a caller-authorized `tdyn_library_t` and register that live library
with the FFI context. Loading an arbitrary untrusted DSO already executes
native code.

Use `langsys.ffi.foreign_exception` through `mlvm_ffi_run`:

1. `install_personality`: supply `resource_id`, the registered `library_id`,
   and `abi: "sysv-amd64-linux-itanium-v1"`. This does **not** install a global
   personality function. It acquires an extra loader reference to the already
   loaded DSO, checks that the fixed version/entry symbols belong to that
   authorized DSO, verifies its ABI version and loader-visible FDE, then
   independently executes normal and throwing probes. The latter must run
   cleanup exactly once and propagate the original C++ exception.
2. `build_landing_pad`: supply a new `resource_id`, `profile_id`, the same
   `abi`, and `symbol: "mlvm_ffi_itanium_cleanup_v1"`. This returns a resource
   naming the precompiled executable boundary, not generated bytes or an
   address integer. Obtain its typed native address via
   `mlvm_ffi_resource_address` and `mlvm_ffi_unwind_landing_pad`.
3. The host calls that function with non-null native work and cleanup
   functions and their user pointer. The cleanup must not throw. Normal work
   returns its integer result after cleanup; if work throws a C++ exception,
   cleanup runs once and the original exception continues unwinding.
4. Quiesce calls and retire every obtained pointer before releasing the pad,
   then release the profile. A live pad makes profile release fail with
   `MLVM_FFI_BUSY`. The retained loader reference is dropped on profile
   release. Keep the originally registered `tdyn_library_t` alive until the
   context is destroyed. Once the caller also closes its last loader reference,
   the dynamic loader removes the DSO's unwind frames.

The compiler emits the provider's actual CFI, LSDA, personality reference,
cleanup code and `_Unwind_Resume`; no synthetic frame bytes are accepted.
Validation establishes this narrow boundary's behavior with known probes, not
the behavior or safety of arbitrary callbacks or a hostile native provider.
The host must keep the callback code and user storage alive and ensure ABI
compatibility. Never unwind through a Tourchstone closure callback, runtime
hook, or an `mlvm_ffi_run` call; the landing-pad address is invoked separately
by the host. A dangling function pointer after release remains invalid.

Separately, `build_va_list` and `read_va_arg` use the ordinary value API. They
represent a scalar AMD64 SysV `va_list` as owned register-save and overflow
bytes plus checked offsets and a promoted-type sequence. This is a bounded
interchange model, **not** a host `va_list` or a pointer-bearing native
object. Aggregate arguments and non-null pointer values are unsupported.
