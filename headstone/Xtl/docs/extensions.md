# Xtl extensions, native calls and project management

## Script-native PEG dialects

The built-in package `xtl::dsl 0.1` uses the same validated Tria grammar
and C-level DSL pipeline as `xtl_dsl.h`, without requiring C callbacks:

```tcl
package require xtl::dsl 0.1
set grammar {program = number ('+' number)*; number = [0-9]+;}
proc lower {input original captures} {
    return $input
}
proc emit {input original captures} {
    return [list expr $input]
}
xtl::dsl define ::arithmetic $grammar {lower emit}
puts [arithmetic compile 20+22]
puts [arithmetic eval 20+22]
```

Each stage is a Tcl command prefix (a list); the engine appends the preceding
stage's output, original source, and capture list as three literal arguments.
Each capture is `{rule begin end next}`, where the range is half-open and the
next index skips the subtree. For inspection, `xtl::dsl parse grammar source`
returns the same capture list. A generated command has `compile`, `eval`,
`compilefile`, and `evalfile` operations. The last stage must emit executable Tcl
for evaluation. Intermediate stages can use Tcl lists/dictionaries as IR.
A failing stage stops compilation; invalid definitions do not publish commands.
Use `rename command {}` to delete a dialect command. This is not a security
sandbox: callback code and emitted scripts execute in the interpreter.

## Native calls

On supported Unix targets native FFI is enabled by default. Disable it with
`-DXTL_USE_FFI=OFF` for builds that do not need native loading.

```tcl
set lib [ffi_load ./libexample.so]
set add [ffi_symbol $lib add]
puts [ffi_call i:ii $add 19 23]
ffi_unload $lib
```

The scalar signature uses one return type, a colon, then one type per argument:

- `v`: void (return only)
- `c`, `h`, `i`: signed char, short, int
- `L`, `l`: native long, signed long long
- `b`: dyncall boolean (DCbool)
- `f`, `d`: float, double
- `s`: NUL-terminated C string pointer
- `p`: raw data pointer, represented as hexadecimal

Handles and resolved function addresses belong to an interpreter, not a
process-global list. Calls to unresolved or unloaded function addresses are
rejected; there is no guarantee of safety if a declaration does not match the
real ABI. Arbitrary pointers, especially strings and returned pointers, require
trusted native code and correct signatures. Callbacks, structs, variadics
and automatic C header import are not yet provided.

For native Tcl source extensions that link against Xtl's API, use
`load ./libfoo.so Foo` (or omit the package name for simple names). Exact
`Foo_Init` initializer names remain accepted. Repeat initialization of the same
loaded module and initializer in one interpreter is skipped. Unlike
`ffi_load`, `load` runs the initializer and returns an empty result.
Initialized modules remain mapped until process exit, including a failed
initializer that may have registered callbacks. Tcl's binary stubs ABI and
upstream extension discovery are not implemented.

## Object model

`package require xtl::oo 0.1` installs the script-level class framework.
Class definitions support `superclass`, `mixin`, `filter`, `variable`,
`constructor`, `destructor` and `method`.

```tcl
::xtl::oo::class create Base {
    method label {} {return base}
}
::xtl::oo::class create Derived {
    superclass Base
    method label {} {return "derived:[next]"}
}
set o [Derived new]
puts [$o label]
$o destroy
Derived destroy
Base destroy
```

The C3 merge rejects inconsistent precedence; mixins precede the class,
and superclass order is respected. `next` invokes the next implementation
with explicitly supplied arguments. Constructors and destructors use the
same chain; overriding implementations are responsible for calling `next`
if they need inherited behavior. Filters wrap method calls and use `next`
to continue. Nested calls during a filter chain bypass the filter layer.
Class destruction protects live instances and dependent classes.

This remains an Xtl-specific object model, not the complete TclOO API.
Dynamic class modification, per-object mixins/filters, TclOO introspection,
object command renaming and the TclOO C API have different or missing semantics.

## Project manager

Install Xtl with CMake, or for development set
`XTL_LIBRARY=/absolute/path/to/headstone/Xtl/library`.
The Tcl library directory is discovered through `auto_path`. The installed
`xtlproject` executable runs trusted project manifests named `Xtlfile.tcl`.

```tcl
package require xtl::project 0.1
xtl::project::metadata name hello version 0.1.0
xtl::project::task compile {} {
    puts [xtl::project::run cc -c main.c -o main.o]
} {main.c} {main.o}
xtl::project::task link {compile} {
    puts [xtl::project::run cc main.o -o hello]
} {main.o} {hello}
xtl::project::default link
```

```sh
xtlproject plan
xtlproject build
xtlproject build compile
```

A deterministic depth-first plan checks dependencies and cycles before
executing any recipe. Recipes run from the project directory. Output-bearing
tasks are skipped if their outputs exist, no input is newer, and no
dependency was rebuilt. Output-less tasks always run. Recipes use the Tcl
runtime, including POSIX command channels (`run` captures stdout and checks
child completion). The implementation is sequential; timestamp granularity,
undeclared inputs, changing recipes, parallelism and hermetic builds require
additional mechanisms.

Local package storage is available through `xtl::localpkg 0.1` and
the project CLI:

```sh
xtlproject install ./packages example 1.0 ./example-package
xtlproject remove ./packages example 1.0
```

A source directory must include a `pkgIndex.tcl`; an install stages then
renames the directory under the selected store. In scripts,
`xtl::localpkg::require ./packages example 1.0` uses Tcl's exact package
version resolution. Removal refuses loaded packages in the current
interpreter. Packages and manifests are trusted; this is a local store,
not yet a remote package registry, signed package distributor or dependency
constraint solver.

## Scope of current implementation

The expanded compiler/VM and script APIs are usable on their documented
domains. They do not establish full Tcl 9.1 conformance. Remaining major work
includes general control-flow lowering, native compilation of arbitrary Tcl,
threaded and stackful coroutines, C API and Windows parity, full TclOO,
general generated Millstone kernel bindings, integrated remote project/package
resolution, and upstream Tcl test-suite conformance. Tests in `tests/phase3`
exercise the supported paths and reject unsupported inputs.
