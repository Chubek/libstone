# XBind manual

XBind is Tourchstone's binding-spec runner and native binding generator. A spec is a
Lua file (`.xbind` or `.lua`) that declares which C headers, symbols, target
languages, and type overrides a library wants. The current implementation can
resolve, execute, recursively validate, and summarize specs through QaMRpp. It
also emits JSON IR, exact C-signature probes, and native bindings.

## Quick start

Build the standalone driver and run the regimen:

```sh
cmake -S tourchstone/xbind -B /tmp/opencode/xbind-build -DXBIND_BUILD_TESTS=ON
cmake --build /tmp/opencode/xbind-build --parallel
ctest --test-dir /tmp/opencode/xbind-build --output-on-failure
```

Useful probes:

```sh
/tmp/opencode/xbind-build/xbind --list-targets
/tmp/opencode/xbind-build/xbind --check-layout tourchstone/xbind
/tmp/opencode/xbind-build/xbind --find-spec hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --check-spec hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --dump-spec hello tourchstone/xbind/examples/hello
/tmp/opencode/xbind-build/xbind --dump-spec Dogfooding tourchstone/xbind
```

## Target backends

Use `--capabilities` to check emitter availability. All thirteen registered
targets have binding emitters; D, Java, and NodeJS use `--emit-d`,
`--emit-java`/`--emit-java-class`, and `--emit-nodejs` respectively.

| Target | Target option examples | DomBind runtime | Default typedef map |
| --- | --- | --- | --- |
| D | `{ module = "name" }` | `dombind/domdbind` | `typedefs/D-Default.sexpr` |
| Go | `{ package = "name" }` | `dombind/domgobind` | `typedefs/Go-Default.sexpr` |
| Java | `{ package = "stone.name", class = "Name" }` | `dombind/domjavabind` | `typedefs/Java-Default.sexpr` |
| Lua | `{ module = "name" }` | `dombind/domluabind` | `typedefs/Lua-Default.sexpr` |
| NodeJS | `{ addon = "name" }` | `dombind/domnodebind` | `typedefs/NodeJs-Default.sexpr` |
| OCaml | `{ library = "name" }` | `dombind/domocamlbind` | `typedefs/OCaml-Default.sexpr` |
| Python | `{ module = "name" }` | `dombind/dompybind` | `typedefs/Python-Default.sexpr` |
| Ruby | `{ extension = "name" }` | `dombind/domrubybind` | `typedefs/Ruby-Default.sexpr` |
| Rust | `{ crate = "name_sys" }` | `dombind/domrustbind` | `typedefs/Rust-Default.sexpr` |
| SML/NJ (`SMLNJ`) | `{ structure = "Name" }` | `dombind/domsmlnjbind` | `typedefs/SMLNJ-Default.sexpr` |
| Crystal | `{ lib = "LibName" }` | `dombind/domcrystalbind` | `typedefs/Crystal-Default.sexpr` |
| Free Pascal (`Pascal`) | `{ unit = "name" }` | `dombind/dompascalbind` | `typedefs/Pascal-Default.sexpr` |
| Tcl | `{ package = "name" }` | `dombind/domtclbind` | `typedefs/Tcl-Default.sexpr` |

`--dump-ir` preserves target options and target-local typedefs. Lua and Python
use `module` as the import name. Ruby uses `extension` as the name passed to
`require` and uppercases its first letter to form the Ruby module constant
(`hello` becomes `Hello`). These names default to the library name and must be
C identifiers; Ruby extension names must start with an ASCII letter.
Go uses `package`, Rust uses `crate`, and OCaml uses `library` as the module
file's basename. SML/NJ uses `structure`; its canonical target name in specs
is `SMLNJ`. Crystal uses `lib` for its `lib` constant, Free Pascal uses `unit`
for its unit basename, and Tcl uses `package` for its package and namespace.
D uses `module` for its D module name (a dotted name such as `pkg.edge` is saved
as `pkg/edge.d`). Java uses `package` and `class` for the generated JNI class,
and loads a native library derived from the class name. NodeJS uses `addon` for
the resulting `<addon>.node` module.

## Spec shape

A spec returns `xbind.library { ... }`. The constructors live in
`lxbind/lxbind.lua` and in the QaMRpp native module built as
`libqamrpp_xbind.so`.

```lua
local xbind = require("lxbind")

return xbind.library {
  name = "hello",
  version = "0.1.0",
  headers = { "hello.h" },
  stdlib = { "typedef", "sexp", "json" },
  targets = {
    xbind.target("D", { module = "hello" }),
    xbind.target("Go", { package = "hello" }),
    xbind.target("Java", { package = "stone.hello", class = "Hello" }),
    xbind.target("Lua", { module = "hello" }),
    xbind.target("NodeJS", { addon = "hello" }),
    xbind.target("OCaml", { library = "hello" }),
    xbind.target("Python", { module = "hello" }),
    xbind.target("Ruby", { extension = "hello" }),
    xbind.target("Rust", { crate = "hello_sys" }),
  },
  typedefs = {
    xbind.typedef("const char *", "string", { ownership = "borrowed" }),
  },
  functions = {
    xbind.func("hello_add", {
      returns = "int",
      params = {
        xbind.param("left", "int"),
        xbind.param("right", "int"),
      },
    }),
  },
}
```

### Library fields

| Field | Required | Meaning |
| --- | --- | --- |
| `name` | yes | Logical library name and default spec basename. |
| `version` | no | Spec/API version. Defaults to `XBIND_VERSION`. |
| `headers` | no | Header paths relative to the spec directory. |
| `stdlib` | no | Planned XBind helper modules requested by the spec. |
| `targets` | no | `xbind.target` entries for the backends the spec selects. |
| `typedefs` | no | Spec-local type-map overrides applied after defaults. |
| `functions` | no | `xbind.func` declarations to bind. |
| `modules` | no | Future grouping surface for larger libraries. |
| `features` | no | Descriptive tags retained in IR; not executable transformation plugins. |

### Constructor contract

- `xbind.target(name, options)` requires a non-empty target name and defaults
  `features` and `typedefs` to arrays.
- `xbind.typedef(c_type, native_type, options)` requires non-empty C and native
  type names. Use options such as `ownership`, `range`, `encoding`, and
  `nullable` to document lowering requirements.
- `xbind.param(name, c_type, options)` requires non-empty names and C types.
- `xbind.func(name, options)` defaults `returns` to `void` and `params` /
  `features` to arrays.
- `xbind.module(name, options)` groups future function/typedef sets.
- `xbind.validate_library(manifest)` checks dense arrays, constructor kinds,
  supported canonical target names, duplicate targets/functions/params/typedefs,
  nonempty fields, identifiers and boolean nullability. Nonempty `modules` are
  rejected rather than silently discarded.

The driver and loadable QaMRpp module share their constructor and validation
implementation. Stock Lua validates the same structural contract. No spec is a
sandbox: execute only trusted Lua. Header checking is a separate compile step;
`--check-spec` alone does not certify the declared C ABI.

## Current repository specs

| Spec | Library | Headers | Bound slice |
| --- | --- | --- | --- |
| `yellowstone/Yellowstone.xbind` | `yellowstone` | `binscript/binscript.h`, `ld/ld.h` | Stable C APIs for binscript and qobjld. qBFD remains header-only C++ for now. |
| `sandstone/Sandstone.xbind` | `sandstone` | `include/sandstone.h` | DomSymAs version/probe/lifecycle/count/builder-save subset. |
| `limestone/Limestone.xbind` | `limestone` | `limestone/*.h` | Compile/module/target/program/buffer query subset. Callback-heavy APIs deferred. |
| `blackstone/Blackstone.xbind` | `blackstone` | `blackstone.h` | Runtime load/query subset. `blackstone_run` is deferred until callbacks land. |
| `firestone/Firestone.xbind` | `firestone` | `Firestone.hpp`, `FireIR.hpp` | Header inventory and all-target matrix only; Firestone has no stable C ABI yet. |
| `jiterati/Jiterati.xbind` | `jiterati` | `include/Jiterati*.hpp` | Optional checkout's C++ JIT/DocIR/DSL/SIMD/native/disassembly inventory; no invented C ABI. |
| `tourchstone/Tourchstone.xbind` | `tourchstone` | `xbind/xbind.h`, `dyninvoke/dyninvoke.h`, `dynload/dynload.h` | Aggregate version/status/query surface. |
| `tourchstone/dyninvoke/DynINVOKE.xbind` | `dyninvoke` | `dyninvoke.h` | ABI execution capability, named builtin types, layout queries and cif destruction. Calls and closures deferred. |
| `tourchstone/dynload/DynLOAD.xbind` | `dynload` | `dynload.h` | Environment creation/destruction/search paths, pointer-return library load/close and inspection queries. Records deferred. |
| `tourchstone/xbind/Dogfooding.xbind` | `dogfooding` | `xbind.h` | XBind's own callback-free query surface. |
| `tourchstone/xbind/examples/hello/hello.xbind` | `hello` | `hello.h` | Minimal fixture with integer, double, and borrowed-string functions. |

## Type maps

Each emitter parses the matching default map in `typedefs/`, applies library-local
`xbind.typedef` entries, then target-local overrides. The maps list:

- `void`
- `bool`, `_Bool`
- `int`, `unsigned int`, `size_t`
- `float`, `double`
- `const char *`, `char *`
- `const unsigned char *`
- `void *`

Any ABI-visible type outside that set must be listed in `typedefs`. Opaque handle
patterns used by the repository specs include:

```lua
xbind.typedef("library_handle *", "opaque", { ownership = "opaque" })
xbind.typedef("const library_handle *", "opaque", { ownership = "opaque" })
xbind.typedef("status_t", "int", { range = "status" })
xbind.typedef("uint64_t", "int", { range = "uint64" })
```

Lua supports `integer` (including the spec alias `int`), `number`, `boolean`,
borrowed `const char *` strings, and `lightuserdata` (including `opaque`). Integer
conversions check the actual compiled C type, including enum underlying types.
Unsigned results above `LUA_MAXINTEGER` raise an error rather than losing bits.
Inputs require exact arity and types; embedded NULs in C strings are rejected.
`nullable=true` permits Lua nil only for pointer inputs. Null pointer results
become nil. Mutable strings, owned-string returns and out-string annotations
are rejected. Buffers may be passed only as explicit, caller-managed opaque
pointers; no length validation or allocation is inferred.

`ownership="owned"` and `ownership="consumed"` describe opaque-handle lifetimes
in IR; they do **not** install a finalizer or prevent double destruction. Call
the matching destructor once and invalidate all aliases. Borrowed strings are
copied into Lua strings; opaque pointers retain no owner.

Python and Ruby accept positional arguments and support bounded C integers
(including explicitly mapped enum types), floating point values, Booleans,
`void`, borrowed `const char *` strings, and unmanaged opaque pointers. Shared
specs can use `int`, `string` and `opaque` in library-wide overrides. The caller
must pass enum values from the documented C enum domain. `nullable=true` allows
`None` / `nil` for pointer inputs. Null pointer results and `void` returns become
`None` / `nil`. Python encodes and decodes C strings as UTF-8. Ruby passes string
bytes unchanged and tags returned strings as UTF-8. Both reject embedded NUL
on input and copy the result. The C function may use a borrowed string only
for the duration of the call and must not re-enter the VM while using its bytes.
Python wraps opaque pointers in named capsules; Ruby uses typed-data objects.
Pass handles back to functions in the same extension with the matching C type.
These wrappers retain no native owner and provide no cleanup or lifetime tracking.

## IR, signature checks and binding generation

```sh
xb=/tmp/opencode/xbind-build/xbind
"$xb" --dump-ir hello tourchstone/xbind/examples/hello > /tmp/opencode/hello.json
"$xb" --emit-check hello tourchstone/xbind/examples/hello > /tmp/opencode/hello-check.cpp
c++ -std=c++20 -fsyntax-only -Itourchstone/xbind/examples/hello /tmp/opencode/hello-check.cpp
"$xb" --emit-lua hello tourchstone/xbind/examples/hello > /tmp/opencode/hello-bind.cpp

# Generate the actual DomLuaBind C API, using its bundled Q compiler.
PYTHONPATH=tourchstone/xbind/dombind/domqlib \
  python3 tourchstone/xbind/dombind/domluabind/generate.py /tmp/opencode/domluabind/capi.h
cc -fPIC -c tourchstone/xbind/examples/hello/hello.c -o /tmp/opencode/hello.o
c++ -std=c++20 -shared -fPIC -I/tmp/opencode -Itourchstone/xbind/examples/hello \
  /tmp/opencode/hello-bind.cpp /tmp/opencode/hello.o \
  $(pkg-config --cflags --libs lua5.4) -o /tmp/opencode/hello.so
LUA_CPATH='/tmp/opencode/?.so' lua5.4 -e 'assert(require("hello").hello_add(2,5)==7)'
```

For Python and Ruby on Linux, using the same `hello.o`:

```sh
xb=/tmp/opencode/xbind-build/xbind
xbind_dir=tourchstone/xbind
hello=$xbind_dir/examples/hello
mkdir -p /tmp/opencode/python /tmp/opencode/ruby

"$xb" --emit-python "$hello/hello.xbind" > /tmp/opencode/python.cpp
python3 "$xbind_dir/dombind/dompybind/generate.py" /tmp/opencode/dompybind/capi.h
c++ -std=c++20 -shared -fPIC -I/tmp/opencode -I"$hello" $(python3-config --includes) \
  /tmp/opencode/python.cpp /tmp/opencode/hello.o \
  -o "/tmp/opencode/python/hello$(python3-config --extension-suffix)"
PYTHONPATH=/tmp/opencode/python python3 -c 'import hello; assert hello.hello_add(2, 5) == 7'

"$xb" --emit-ruby "$hello/hello.xbind" > /tmp/opencode/ruby.cpp
PYTHONPATH="$xbind_dir/dombind/domqlib" \
  python3 "$xbind_dir/dombind/domrubybind/generate.py" /tmp/opencode/domrubybind/capi.h
ruby_sdk="ruby-$(ruby -e 'print RUBY_VERSION.split(".").first(2).join(".")')"
c++ -std=c++20 -shared -fPIC -I/tmp/opencode -I"$hello" \
  /tmp/opencode/ruby.cpp /tmp/opencode/hello.o $(pkg-config --cflags --libs "$ruby_sdk") \
  -o /tmp/opencode/ruby/hello.so
ruby -I/tmp/opencode/ruby -rhello -e 'raise unless Hello.hello_add(2, 5) == 7'
```

Build the Go package and Rust FFI library from the same spec:

```sh
mkdir -p /tmp/opencode/go
"$xb" --emit-go "$hello/hello.xbind" > /tmp/opencode/go/hello.go
cp "$hello/hello.c" "$hello/hello.h" /tmp/opencode/go/
(cd /tmp/opencode/go && go mod init example.com/hello && CGO_ENABLED=1 go build .)

"$xb" --emit-rust "$hello/hello.xbind" > /tmp/opencode/hello_sys.rs
"$xb" --emit-check "$hello/hello.xbind" > /tmp/opencode/hello-check.cpp
c++ -std=c++20 -fsyntax-only -I"$hello" /tmp/opencode/hello-check.cpp
ar rcs /tmp/opencode/libhello.a /tmp/opencode/hello.o
rustc --edition=2021 --crate-name hello_sys --crate-type rlib \
  -L native=/tmp/opencode -l static=hello /tmp/opencode/hello_sys.rs \
  -o /tmp/opencode/libhello_sys.rlib
```

Build the Go source with cgo enabled and a GCC- or Clang-compatible C11
compiler. The generated C preamble checks the declared signatures. Make the
headers available to cgo and provide the C implementation as a source file in
the Go package or through the linker. The Go wrapper exports names such as
`HelloAdd` for `hello_add` and uses checked scalar conversions. It copies
borrowed strings, uses `*string` for nullable strings, and panics when an
argument is out of range or contains an embedded NUL. Explicitly mapped
unmanaged pointers use `unsafe.Pointer`; the caller owns the lifetime.

For Rust, compile the separate `--emit-check` C++ probe against
the headers for the build target before compiling the Rust source and linking
the C library. Rust 1.82+ is required. Calls through the Rust C declarations
require `unsafe`; the caller must honor the C API's pointer, lifetime and
threading contracts. Rust uses the target's C scalar types and raw pointers
for C strings and buffers, and requires explicit `opaque` mappings for
pointers to otherwise unknown object types. Unknown by-value types (including
custom aliases and enums) and non-C calling conventions are unsupported.

For OCaml, generate both halves from the same spec and link them with the C
implementation:

```sh
mkdir -p /tmp/opencode/ocaml
"$xb" --emit-ocaml "$hello/hello.xbind" > /tmp/opencode/ocaml/hello_stubs.c
"$xb" --emit-ocaml-ml "$hello/hello.xbind" > /tmp/opencode/ocaml/hello.ml
cc -std=c11 -I"$(ocamlc -where)" -I"$hello" -c /tmp/opencode/ocaml/hello_stubs.c \
  -o /tmp/opencode/ocaml/hello_stubs.o
cp /tmp/opencode/hello.o /tmp/opencode/ocaml/hello_impl.o
printf 'let () = assert (Hello.hello_add 2 5 = 7)\n' > /tmp/opencode/ocaml/main.ml
(cd /tmp/opencode/ocaml && \
  ocamlc -custom -o example hello_stubs.o hello_impl.o hello.ml main.ml && ./example)
```

The generated C11 stubs verify signatures with GCC or Clang. Use `ocamlopt`
instead of `ocamlc -custom` to build native OCaml code. OCaml uses checked scalar
conversions and `option` for nullable strings and annotated nullable pointers.
The stubs copy borrowed strings and reject embedded NUL on input. Explicitly
mapped opaque pointers are caller-managed `nativeint` handles.

For SML/NJ, use the 32-bit x86 Linux runtime with NLFFI (`ml-nlffigen` and
the `$c/c.cm` library). A compiler with 32-bit C development support is required
for the bridge, even when building on a 64-bit Linux host.

```sh
mkdir -p /tmp/opencode/smlnj
"$xb" --emit-smlnj "$hello/hello.xbind" > /tmp/opencode/smlnj/Hello.sml
"$xb" --emit-smlnj-c "$hello/hello.xbind" > /tmp/opencode/smlnj/bridge.c
cc -m32 -std=c11 -shared -fPIC -DXBIND_SMLNJ_IMPLEMENTATION \
  -I"$hello" /tmp/opencode/smlnj/bridge.c "$hello/hello.c" \
  -o /tmp/opencode/smlnj/libxbind_smlnj.so
```

The generated `Hello.sml` includes the `DynLinkage` loader and `ml-nlffigen`
instructions. The C bridge verifies signatures when compiled and exposes plain
prototypes to `ml-nlffigen`. The resulting structure takes tuple arguments,
e.g. `Hello.hello_add (2, 5)`. It supports C `int`, `unsigned int`, Boolean,
`double`, `void` returns, and borrowed C strings; `nullable=true` maps a
string input or return to an SML `option`. `int` conversions check the tagged
SML range; use an explicit `Int32.int` map for the full C `int` range.

For Crystal and Free Pascal, generate raw C declarations and compile the
companion `--emit-check` probe before linking. The following commands reuse
the probe and `hello.o` built above:

```sh
mkdir -p /tmp/opencode/crystal /tmp/opencode/pascal
"$xb" --emit-crystal "$hello/hello.xbind" > /tmp/opencode/crystal/bindings.cr
printf 'require "./bindings"\nraise "unexpected sum" unless LibHello.hello_add(2, 5) == 7\n' \
  > /tmp/opencode/crystal/main.cr
(cd /tmp/opencode/crystal && crystal build main.cr --link-flags /tmp/opencode/hello.o && ./main)

"$xb" --emit-pascal "$hello/hello.xbind" > /tmp/opencode/pascal/hello.pas
printf 'program main;\n{$mode delphi}\nuses hello;\nbegin if hello_add(2, 5) <> 7 then Halt(1); end.\n' \
  > /tmp/opencode/pascal/main.pas
(cd /tmp/opencode/pascal && fpc -Fu. -k/tmp/opencode/hello.o main.pas && ./main)
```

Save the Pascal output under its lowercase unit name. Both targets expose C
strings and other pointers as raw values; the caller must honor the C API's
nullability, mutability, and lifetime rules. An explicit Pascal mapping for a
C scalar typedef must match the typedef's underlying C ABI type.

For Tcl, use the Tcl 8.6 headers and libraries. On Linux, with `pkg-config`
pointing to the Tcl 8.6 SDK:

```sh
mkdir -p /tmp/opencode/tcl
"$xb" --emit-tcl "$hello/hello.xbind" > /tmp/opencode/tcl/hello_stubs.cpp
c++ -std=c++20 -shared -fPIC -I"$hello" $(pkg-config --cflags tcl) \
  /tmp/opencode/tcl/hello_stubs.cpp /tmp/opencode/hello.o \
  $(pkg-config --libs tcl) -o /tmp/opencode/tcl/hello.so
tclsh <<'EOF'
load /tmp/opencode/tcl/hello.so Hello
if {[::hello::hello_add 2 5] != 7} {error "unexpected sum"}
EOF
```

The extension publishes the manifest version under `package` and registers
commands in `::<package>::`. It checks scalar ranges and converts borrowed
C strings to and from UTF-8. A nullable argument or result uses a zero- or
one-element list: `{}` represents NULL and `[list ""]` represents an empty
string. Opaque handles must stay in their typed Tcl objects and do not own
native memory.

For D, generate an `extern(C)` module and link it with the C object using any
D compiler (DMD, LDC, or GDC):

```sh
mkdir -p /tmp/opencode/d
"$xb" --emit-d "$hello/hello.xbind" > /tmp/opencode/d/hello.d
printf 'import hello; void main() { assert(hello_add(2, 5) == 7); }\n' > /tmp/opencode/d/main.d
(cd /tmp/opencode/d && ldc2 -I. main.d hello.d /tmp/opencode/hello.o -of=demo && ./demo)
```

For Java, generate both halves and compile the JNI stubs plus a Java host
(set `JAVA_HOME` to a JDK; use `$JAVA_HOME/include` and
`$JAVA_HOME/include/linux` for the JNI headers):

```sh
mkdir -p /tmp/opencode/java
"$xb" --emit-java "$hello/hello.xbind" > /tmp/opencode/java/hello_jni.cpp
"$xb" --emit-java-class "$hello/hello.xbind" > /tmp/opencode/java/Hello.java
c++ -std=c++20 -fPIC -shared -I"$hello" -I"$JAVA_HOME/include" \
  -I"$JAVA_HOME/include/linux" /tmp/opencode/java/hello_jni.cpp \
  /tmp/opencode/hello.o -o /tmp/opencode/java/libhello_jni.so
printf 'import stone.hello.Hello;\npublic class Main { public static void main(String[] a) { if (Hello.hello_add(2,5)!=7) throw new RuntimeException(); } }\n' \
  > /tmp/opencode/java/Main.java
(cd /tmp/opencode/java && "$JAVA_HOME/bin/javac" -d . Hello.java Main.java \
  && "$JAVA_HOME/bin/java" -Djava.library.path=. -cp . Main)
```

For NodeJS, generate a Node-API addon and load it with `require` (Node-API 8+):

```sh
mkdir -p /tmp/opencode/nodejs
"$xb" --emit-nodejs "$hello/hello.xbind" > /tmp/opencode/nodejs/hello_node.cpp
c++ -std=c++20 -shared -fPIC -I"$hello" -isystem /usr/include/node \
  /tmp/opencode/nodejs/hello_node.cpp /tmp/opencode/hello.o \
  -o /tmp/opencode/nodejs/hello.node
node -e 'console.log(require("/tmp/opencode/nodejs/hello.node").hello_add(2, 5))'
```

The C strings, byte views and opaque handles exposed by these three backends
are raw C pointers; the caller is responsible for nullability, mutability,
encoding, and lifetime. Java opaques are unmanaged `long` values, NodeJS
opaques are typed external handles, and `size_t` maps to a BigInt on NodeJS.

IR schema version 1 preserves declaration order, sorted annotation keys,
library/version/path, headers, stdlib and feature tags, target options and
typedefs, function signatures and parameter annotations. The path records spec
provenance; repeated invocations with the same path produce identical bytes.
The IR is a spec IR, not a header AST. `--emit-check` emits `std::is_same_v`
assertions against the included declarations, diagnosing missing symbols and
return/parameter mismatches without linking. The Lua, Python, Ruby and Tcl emitters
include these assertions in their output. Inventory-only C surfaces cannot emit
bindings.

Generation writes source to stdout, diagnostics to stderr, and never emits a
partial source on lowering failure. Exit codes: 0 success, 1 spec/lowering error,
2 invalid command usage. The CLI looks for installed data relative to the
executable before falling back to the configured install or source-tree path.
Set `XBIND_DATA_DIR=/prefix/share/xbind` to override the root. The C++ emitter
APIs accept an explicit data root.

## Validation regimen

Use the full Tourchstone build when changing shared loader/invoker pieces:

```sh
cmake -S tourchstone -B /tmp/opencode/tourchstone-build \
  -DTOURCHSTONE_BUILD_XBIND=ON \
  -DTOURCHSTONE_BUILD_DYNLOAD=ON \
  -DTOURCHSTONE_BUILD_DYNINVOKE=ON
cmake --build /tmp/opencode/tourchstone-build --parallel
ctest --test-dir /tmp/opencode/tourchstone-build --output-on-failure
```

For spec-only work, run the signature and generated-module tests as well:

```sh
cmake -S tourchstone/xbind -B /tmp/opencode/xbind-build -DXBIND_BUILD_TESTS=ON
cmake --build /tmp/opencode/xbind-build --parallel
ctest --test-dir /tmp/opencode/xbind-build --output-on-failure

for spec in \
  yellowstone/Yellowstone.xbind \
  sandstone/Sandstone.xbind \
  limestone/Limestone.xbind \
  blackstone/Blackstone.xbind \
  firestone/Firestone.xbind \
  tourchstone/Tourchstone.xbind \
  tourchstone/dyninvoke/DynINVOKE.xbind \
  tourchstone/dynload/DynLOAD.xbind \
  tourchstone/xbind/Dogfooding.xbind \
  tourchstone/xbind/examples/hello/hello.xbind
do
  /tmp/opencode/xbind-build/xbind --check-spec "$spec" .
done
```

Optional stock Lua validation:

```sh
lua5.4 -e 'package.path="tourchstone/xbind/lxbind/?.lua;"..package.path; local x=require("lxbind"); local m=assert(loadfile("tourchstone/xbind/examples/hello/hello.xbind"))(); x.validate_library(m); print(m.name, #m.targets, #m.functions)'
```

## Current limitations

- Header parsing and source-span preservation are not implemented yet.
- `compilers/` directories remain reserved; emitters live in `xbind_codegen*.cpp`.
- Enums explicitly mapped to integers work. Records, callbacks, automatic
  `T **` out-parameter/buffer marshalling and ownership-transfer wrappers do not.
- `Yellowstone.xbind` requires out-string marshalling: signature checks pass,
  but the emitters reject this unsupported lowering.
- `firestone/Firestone.xbind` is intentionally a header inventory because
  Firestone currently exposes C++ headers, not a stable extern-C surface.
- `--dump-spec` remains the concise summary; use `--dump-ir` for annotations,
  typedefs, target options and feature tags.

See `REGIMEN.md` for staged implementation goals.
