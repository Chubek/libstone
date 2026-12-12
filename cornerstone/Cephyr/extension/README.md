# Cephyr CCAMR extensions

Start the file at byte zero with a versioned extension directive. The quoted
value is its case-sensitive canonical name, independent of the filename:

```lua
{!CephyrExtension:(v1, "BuildChecks")}
local c = cephyr

c.on("desugar", "observe_c", function(ctx)
    c.report("note", "build.checked", "Checking " .. ctx.input_name)
end)

c.directive("answer", function(ctx)
    local n = math.tointeger(tonumber(ctx.text))
    if not n or n < 0 or n > 2147483647 then
        c.report("error", "answer.invalid", "Expected a nonnegative C int")
        return
    end
    c.define_integer("cephyr_answer", n)
end)
```

Save it as `scripts/build.ccamr`. Load it by name or by direct path:

```sh
CEPHYR_EXTENSION_PATH=scripts:/opt/project/extensions cephyr --extension BuildChecks -fsyntax-only answer.c
cephyr -CX ./scripts/build.ccamr -fsyntax-only answer.c
```

```c
#pragma cephyr answer 42
int answer(void) { return cephyr_answer; }
```

See [configuration](CONFIGURATION.md) for TOML, search order, and capability grants.
Each selected extension gets its own CCAMR state; closures and globals persist
through its callbacks for that compilation.

## Compiler callbacks

- `cephyr.on(stage, name, callback [, target_triple])` registers a hook for
  `"desugar"` (raw C), `"analyze"` (canonical MIR), or `"rewrite"` (MIR at
  that point in the SDK pipeline). Hooks observe the input.
- `cephyr.directive(name, callback [, target_triple])` registers a handler
  for `#pragma cephyr NAME ...` or `#pragma GCC NAME ...`, including their
  `_Pragma` forms. Registration is allowed during initial script execution.
- Callbacks receive a snapshot with `stage`, `text`, `input_name`,
  `target_triple`, `target_architecture`, `target_abi`, `mir_schema_version`,
  and `flags`. Directive callbacks also get `directive_name`, `line`,
  and `column`. A directive's `text` is its unexpanded argument text.
- `cephyr.report(severity, code, message [, file [, line [, column]]])`
  reports a `"note"`, `"warning"`, or `"error"` during a callback. Omitted
  locations use the input path or pragma location.
- `cephyr.define_integer(name, value)` emits a C enum constant from a directive
  callback, at most once per invocation. Use a C identifier and an integer
  between `0` and `2147483647`.

Callback return values are ignored. A reported error or an uncaught extension
error rejects the compilation.

## Directives, PPX, and serialization

CCAMR's `meta` and `ppx` libraries operate on extension source and syntax
trees. `meta.ast()` and `meta.directives()` start with the loaded script;
`meta.parse` can replace that working tree. Directives are metadata. Use
`meta.expand_directives` to run procedural macros explicitly.

```lua
local script = meta.ast()
local body = script.children[2]
local document = meta.serialize(script, {format = "sexpr"}) -- memory buffer
meta.serialize(script, {format = "json", sink = "file", path = "./out/script.json"})
meta.serialize(body, {format = "bson", sink = "mmap", path = "./out/body.bson"})
```

Formats are `sexpr`, `json`, `yaml`, and `bson`. File sinks return the byte
count and require a configured `write_roots` entry covering the destination.
Output paths used by scripts are relative to the process working directory.

Use `ppx.rewrite(document, executable, ...)` for an external PPX. Cephyr
requires `--allow-extension-ppx` for this: the executable receives the AST on
stdin and returns a validated serialized AST on stdout. In-process tools such
as `ppx.parse`, `ppx.walk`, and `ppx.transform` are available without that flag.
See the [CCAMR meta guide](../../../headstone/CCAMR/docs/meta.md) for the full API.

## Millstone kernel profiles

Generate a C interface, a single implementation translation unit, and a
profile-specific CCAMR extension from Millstone's manifest. From
`cornerstone/Cephyr/extension/millstone`, with Python 3.11+ and PyYAML:

```sh
python3 profile.py keys --out build --explain
cephyr -CX ./build/keys.ccamr -Ibuild -I../../../../millstone/kernels -c consumer.c
python3 profile.py keys --out build --check
python3 profile.py tty_harness --out build --cc cc --cflag=-D_GNU_SOURCE --check
python3 check_directives.py /path/to/cephyr
```

Set `--config` to a project TOML file following the supplied Millstone.toml.
Include the generated header in consumers and compile the generated
`<profile>_impl.c` exactly once into the final binary. Load the matching
extension in every Cephyr compile (or configure its path in
`[extensions].load`). Use one resolved profile for the whole binary.
`--explain` prints a dependency path for every selected kernel. The generator
handles cyclic manifest references by emitting all switches before the includes.

`#pragma cephyr millstone_require termkey` accepts direct and transitive
members and diagnoses missing names at the pragma. The raw-C hook checks
known POSIX dependencies against bare ELF, Windows and WebAssembly target
families. Other kernels and targets need their own compile probes.
`--check` builds two consumers, links the implementation, and runs on the
host. Profiles containing termkey also decode a split UTF-8 character.
Use a native target and a compiler with the headers and facilities required
by the selected kernels. Host C compiler probes exercise the kernels;
`check_directives.py` exercises the Cephyr driver and extension diagnostics.

### Runtime bindings

From the Millstone extension directory, generate the default SDK profile with

```sh
python3 -m pip install -r requirements.txt
python3 profile.py runtime_containers --out build --explain
```

The existing manifest supplies dependency order, headers and implementation
switches. Only explicit roots receive adapters. The generator emits the C
implementation once, a JSON operation catalog, C++ adapter and registry
includes, and a C translation unit referencing the bound types and functions.
Use a separate output directory per runtime profile. Pass
`--project /path/to/cephyr` to project that unit to a .sexp interface with
the generated extension active. Pass `--embed --cc cc` for the SDK's runtime
mode. See [SDK build options](../RUNTIME.md).

```c
#pragma cephyr millstone_require vec
#pragma cephyr millstone_export vec
#pragma cephyr millstone_handle mulib_vec_t
```

The first directive checks membership including dependencies. The others
assert that the selected profile exports the named adapter and recognizes
the managed type. They do not change the profile or synthesize ownership.

### Automatic descriptor generation

Add a managed container to a profile with `bindings = true` or pass
`--runtime`. Each root gets a descriptor in `build/bindings/NAME.toml`.
The adapter generator reads those same files. No descriptor is required
in the source tree. Use `--cpp /path/to/cc` to select the declaration
preprocessor. This is separate from the optional Cephyr projection.

The preprocessor expands kernel includes with minimal standard typedefs.
pycparser reads public prototypes and the fields of `mulib_NAME_t`.
The host compiler supplies actual layouts. Discovery recognizes init/free
or create/destroy, length or size, byte-stride push/pop pairs, indexed
access and integer operations with up to two int64_t inputs. Map values
and arena cells have explicit ownership policies checked against the
declarations. Unsupported callbacks and arbitrary pointer arguments are
skipped. A missing lifecycle or no supported operations stops generation.

For a custom policy, copy a generated file such as `build/bindings/queue.toml`
to a separate directory and pass that directory via `--bindings`. A matching
file replaces inference for that kernel only. Keep overrides outside the
output directory. Descriptors
are trusted build inputs containing C++20 snippets. The generator supplies
New, Destroy and Size and an instance named self with the specified type.
The pointer flag selects pointer storage. Optional state declares additional
members. The init and destroy snippets own the instance lifetime. Destroy
must not throw. Size is an expression. Each operation takes a handle and
up to two signed 64-bit arguments named x and y. Return an integer for i64
operations. The helpers require and found translate allocation and lookup
failures. Use direct mulib_NAME(...) calls so the generator can resolve their
addresses in runtime mode. The C++ compiler checks calls against header types.
Profile generation does not infer pointer ownership from C declarations.
