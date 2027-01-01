# Profile extensions

## SDK and provider requirements

Both profile domains accept requirements after `arch`. These declarations
record the exact SDK and provider releases expected by a generator's
deployment:

```text
requires sdk myorg.protocol-sdk 2.4.0
requires tourchstone dynload kernels.millstone.popcount 1.0.0
```

`requires sdk NAME VERSION` identifies an SDK. `requires tourchstone
COMPONENT NAME VERSION` identifies a provider or interface under `xbind`,
`dynidl`, `dynload`, `dyninvoke`, or `extens1bl`. Names are case-sensitive,
dot-separated identifiers: each segment begins with an ASCII letter or `_`,
followed by ASCII letters, digits, `_`, or `-`. The whole name may be up to
128 bytes. Versions are exact `MAJOR.MINOR.PATCH` triples of unsigned 32-bit
decimal integers. Leading zeros, ranges and version suffixes are rejected.
Up to 32 requirements are allowed. Repeating the same SDK or the same
component/name pair is an error, even with a different version.

YASS validates the declarations and writes them in a deterministic order in
the canonical `profile.yass`. The file is embedded in the generator and
included in its artifact manifest. Running the generated executable with
`requirements` prints the same declaration lines from the embedded profile
for comparison with a deployment inventory. YASS does not resolve them, test which
versions are installed, authorize native execution, or load anything in
response to a declaration.

Use the established Tilly host path when a pipeline needs a native kernel:

```tilly
G:ImportKernel(Bits){kernels.millstone.popcount};
Bits:mulib_popcount_u64{255};
```

For example, `TILLY_ALLOW_NATIVE_KERNELS=1 build/yass kernel program.tly`
uses Extens1bl's Tilly host and KernCC's Millstone catalog. Tilly resolves the
catalog entry and uses DynLOAD/DynIDL to validate the executable artifact
and its interface. Native permission and catalog selection remain separate
host settings, as described in [Tilly's README](../../../mortarstone/Tilly/README.md#runtime-imports-through-kerncc).
The nominal version in the sample declaration is deployment metadata; the
Tilly import does not read it.

## CCAMR build-time expansion

A `joint_sygus` profile can declare `expand ccamr` and supply `sygus` lines
as the seed. The normal build includes the in-process CCAMR adapter. Explicitly
select a local, trusted script at generation time:

```sh
build/yass generate ProtocolGen.yass build/ProtocolGen --ccamr-profile expand.lua
```

The script runs once in a fresh CCAMR state. `yass_seed` is a string
containing the normalized seed; the first result must be a string
containing complete concrete SyGuS. For example, this script changes the
seed grammar's Boolean constants from `false` to `true`:

```lua
local expanded = string.gsub(yass_seed, "false", "true")
return expanded
```

YASS assigns no host capabilities or application callbacks to this
interpreter. The hook limits script size (16 KiB), VM steps (100,000 per Lua
thread), CCAMR's tracked heap (4 MiB), and expanded profile body size
(48 KiB including `sygus ` prefixes). Use only trusted scripts; CCAMR is an
in-process interpreter, not a sandbox.

The returned SyGuS goes through the usual typed parsing, plan construction,
and plan replay before generation can publish. YASS writes the concrete
`sygus` lines into `profile.yass`; the expansion directive and local script
path are absent. The generated synthesizer does not run the script and
still verifies that dynamic inputs use the frozen grammar, then verifies
candidate evidence through the normal Henpeck and SMTLIB2 checks.
