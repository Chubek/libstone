# CCAMR and Xtl extensions

Extensions use actual `headstone/CCAMR` and `headstone/Xtl`, not emulated script
syntaxes or shelling out to another Lua/Tcl implementation. Both adapters run a
fresh interpreter per request and publish proof context as read-only host
queries. A script may generate a proof candidate with built-in tactics or
construct/return its own serialized certificate. The SDK independently checks
the complete original judgment, canonical theory and policy after script return.

## CCAMR (`lhenpeck`)

```lua
local proposition = lhenpeck.goal()
if #proposition == 0 then return nil end
local proof = lhenpeck.prove('auto')
if proof then return proof end
return lhenpeck.prove('linarith')
```

`lhenpeck` is an interpreter-local native namespace, preinstalled by
`Extensions/CCAMR/LHenpeck.hpp`. Register source with
`Henpeck::sdk::ccamr_adapter::add_script(registry, name, roles, source)`.
The script result is a string (candidate bytes/presentation) or nil (no
result). Other types, including true, are errors. Available functions:

- `goal()`: printable judgment; `claim()`: canonical `HPG1` judgment bytes.
- `theory()`: canonical theory identity bytes; `role()`: prover or filter.
- `axiom_policy()`: canonical requested allowlist; `allow_classical()`: boolean.
- `prove(method)`: checked built-in candidate or nil, prover role only.
- `presentation()`: filter text; `dependencies()`: canonical dependency set.

Filter example (presentation only):

```lua
return lhenpeck.presentation():upper()
```

Default-deny host capabilities, fresh interpreter, source/instruction/heap
limits and a separate native tactic-call ceiling are supplied by the adapter.
A tactic call's work is subject to its own proof limits, not the Lua instruction
count. Native tactic resource errors fail the request even if the script
catches them. These safeguards are not a security sandbox.

## Xtl

```tcl
if {[henpeck_role] ne "prover"} {error wrong-role}
set candidate [henpeck_prove auto]
if {$candidate eq ""} {set candidate [henpeck_prove linarith]}
return $candidate
```

The `Extensions/Xtl/LHenpeck.hpp` adapter is explicitly *trusted*; register
with `Henpeck::sdk::xtl_adapter::add_trusted_script(registry, name, roles, source)`.
Corresponding interpreter-local commands: `henpeck_goal`, `henpeck_claim`,
`henpeck_theory`, `henpeck_role`, `henpeck_axiom_policy`,
`henpeck_allow_classical`, `henpeck_prove method`, `henpeck_presentation`,
`henpeck_dependencies`. The script result is a length-aware byte string; an
empty prover result means Unknown. A filter may legitimately return empty
text. Example: `string toupper [henpeck_presentation]`.
Only successful script completion yields a result; `return -code error`
reports a script error even if the returned text is a valid certificate.
Native tactic resource errors fail the request even if the script catches them.

Xtl offers no proof-budget-aware timeout for arbitrary script execution and
has host facilities. Only execute user-authorized, trusted scripts in this
in-process adapter. Its source/result/tactic-call limits do not bound total
interpreter work. This is separate from checker limits and theorem soundness.

## Building and tests

From the Libstone repository root:

```sh
cmake -S cornerstone/Henpeck/Extensions -B build/henpeck-ext \
    -DHENPECK_EXTENSIONS_XTL=ON
cmake --build build/henpeck-ext --parallel 2
ctest --test-dir build/henpeck-ext --output-on-failure -R '^henpeck_extension_'
```

CMake exposes `Henpeck::extension_sdk`, `Henpeck::extension_ccamr` (enabled
by default) and `Henpeck::extension_xtl` (opt-in). A source-tree Xtl build uses
the repository's real library with unrelated JIT/FFI/GUI dependencies disabled;
if an Xtl target exists already, use it as configured by the host. Native
extensions and CCAMR also work without Xtl. The three dedicated tests exercise
successful proof candidates, invalid candidate rejection, checked presentation
identity, policy, no-result cases, tactic-call limits and a loaded C11 plugin.
