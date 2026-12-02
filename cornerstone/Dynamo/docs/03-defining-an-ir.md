# 3. Defining an IR

A Dynamo IR project is a directory with four kinds of files. This chapter
specifies them; the projects under [../examples/](../examples/README.md)
instantiate them. The [driver README](../driver/README.md) describes the
working commands; see [STATUS.md](STATUS.md) for what the host supports.
Individual example READMEs distinguish tested fixtures from illustrative
interfaces.

## 3.1 The minimum required set

To define an IR, provide at least:

1. a clean `Dynamo.toml`;
2. a C11 ABI declaration header;
3. the IR kind in TOML;
4. the semantic facet profiles in CCAMR Lua;
5. the data-plane contracts with JSON Schemas.

## 3.2 `Dynamo.toml`

`dynamo init [--scaffold-script]` writes a clean project file. The optional
scaffold script may be in any language; it is executed through its shebang.
The C11 wrapper `dynamo-init.c` implements the verb: it exports the
initialisation context to the scaffold script as environment variables
(`DYNAMO_PROJECT_DIR`, `DYNAMO_SCHEMA_VERSION`, `DYNAMO_IR_NAME`,
`DYNAMO_IR_KIND`, `DYNAMO_IR_VERSION`, `DYNAMO_IR_DESCRIPTION`), spawns the
script through its shebang, and collects `key = value` lines from the
script's stdout as the IPC channel; the boundary stays a defined process
contract rather than embedding host behaviour in the specification. The full
contract is documented in [../driver/README.md](../driver/README.md).

The keys below are **pinned** as schema version `dynamo.ir/v1` (decision #1
in [STATUS.md](STATUS.md)) and are validated by
[../driver/schema/dynamo-ir-v1.schema.json](../driver/schema/dynamo-ir-v1.schema.json).

```toml
schema = "dynamo.ir/v1"
name = "threeaddr"
version = "0.1.0"
description = "A linear three-address code with constant propagation"

[ir]
kind = "linear"            # linear | tree | graphical | stack_vm | register_vm | <custom>
profile = "facets/ir.threeaddr.lua"

[abi]
header = "threeaddr.h"
binding = "tourchstone/xbind"

[control_plane]
entry = "facets/ir.threeaddr.lua"
serialisation = ["sexp", "json", "yaml"]

[data_plane]
schemas = "contracts/*.schema.json"
documents = "contracts/*"
homoiconic = "contracts/homoiconic.scm"  # optional; data that is also a program

[facets]
analysis = ["facets/analysis.threeaddr.lua"]
rewrite = ["facets/rewrite.threeaddr.lua"]
proof = []
synthesis = []

[benchmark]
enabled = false           # opt-in only; see 07-benchmarking.md
profile = "dynamo"
```

`ir.kind` may be `linear`, `tree`, `graphical`, `stack_vm`, `register_vm`, or a
new profile defined in CCAMR Lua and referenced by name. A custom profile is
how non-traditional machines — stack-based VMs, SSA-based abstract machines,
SIMT models, tensor accelerators — are described without forcing them into a
register-machine vocabulary.

TOML reading is the job of `third_party/tomlc99` in the planned C host. The
delivered Python driver reads TOML with the standard-library `tomllib` and
validates the resulting document against the pinned JSON Schema — a
documented bridge limitation recorded in
[../driver/README.md](../driver/README.md), not a second source of truth.
Keep the key names above stable: examples and the interop registry refer to
them.

## 3.3 C11 ABI header

The header declares the principal functions of the IR. It does not need an
implementation: Dynamo generates or binds the implementation later. By
convention the file is named after the IR; a different name must be recorded
under `[abi]`.

```c
/* Illustrative C11 ABI declaration; no implementation is required. */
#ifndef DYNAMO_THREEADDR_H
#define DYNAMO_THREEADDR_H

#include <stddef.h>
#include <stdint.h>

typedef struct dynamo_ir      dynamo_ir;
typedef struct dynamo_facet   dynamo_facet;

dynamo_ir    *dynamo_ir_create(const char *name, const char *kind);
void          dynamo_ir_destroy(dynamo_ir *);
int           dynamo_ir_load_contract(dynamo_ir *, const char *path);
int           dynamo_ir_run_facet(dynamo_ir *, const dynamo_facet *, void *result);

#endif /* DYNAMO_THREEADDR_H */
```

`tourchstone/xbind` is the intended surface for generating bindings from such
a header; `cornerstone/Amalgam8` is the precedent for emitting header-only C11
APIs from a specification.

## 3.4 Control-plane facet scripts

The semantic facets are implemented in interconnected CCAMR Lua scripts. The
Lua source is ground zero: CCAMR serialises its AST into S-expressions, JSON,
YAML or BSON — to a file, a memory-mapped file or a memory buffer — and Dynamo
recovers the semantics from that stream.

Three CCAMR facilities are used deliberately:

- **Directives.** `{!Name#target:(params)}` annotations and global directives
  are non-executable records that survive serialisation. They mark the facet,
  the IR kind, preconditions and trust levels.
- **Metaprogramming.** The `meta` and `ppx` libraries allow directives to be
  expanded into macros and AST nodes to be authored and rewritten. Generation
  stays in the specification layer; it does not become arbitrary host behaviour
  in the architectural semantics.
- **Gradual typing.** `typing.NewTerm(name, callback)` registers a new type
  term in the typing environment. CCAMR does not judge these types unless
  invoked; they are semantic hints, and they are serialised with the AST.

An illustrative facet script:

```lua
-- Illustrative: a facet profile for the planned ldynamo host.
-- {!dynamo.facet#analysis:(ir, contracts)}
-- {!dynamo.requires#wetstone:(dataflow-analysis)}

local typing = require("typing")

local Value = typing.NewTerm("ThreeAddr.Value", function(v)
    return type(v) == "table" and v.kind ~= nil
end)

local profile = {
    facet = "analysis",
    ir = "threeaddr",
    form = "linear",
    domain = "constant",
    transfer = function(op, env)
        if op.name == "const" then
            return { kind = "constant", value = op.value }
        end
        if op.name == "add" then
            local a, b = env[op.a], env[op.b]
            if a.kind == "constant" and b.kind == "constant" then
                return { kind = "constant", value = a.value + b.value }
            end
        end
        return { kind = "top" }
    end,
}

return profile
```

`ldynamo` is loaded by default in the planned host, so a facet script does not
`require` it. Its facilities are drawn from the libstone Pebbles listed in
[../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml).

## 3.5 Contracts

The data plane is described in [04-contracts.md](04-contracts.md). In brief:
every contract has a JSON Schema; YAML, CSV, JSON and S-expression documents are
validated through those schemas using `third_party/valijson`; SQLite is a
data sink for large fact tables. Contracts may be written by hand, synthesised
through `headstone/SMTLIB2`, or proposed through `third_party/openaipp`.
Homoiconic contracts — data that is also a program — use `third_party/S7`.

## 3.6 Project checklist for agents

- [ ] `Dynamo.toml` declares the IR kind, ABI header and facets.
- [ ] The ABI header is valid C11 and declares only the principal functions.
- [ ] Each facet script carries a `{!dynamo.facet#…}` directive and names the
      Pebbles it binds to.
- [ ] Each contract has a schema; schemas reject unknown keys.
- [ ] `[benchmark] enabled` is `false` unless a user requested measurement.
- [ ] `README.md` says what the project demonstrates, labels illustrative
      parts, and lists the Pebbles it touches.
- [ ] `interop/PEBBLE_BINDINGS.yaml` has a row for every Pebble used.

## 3.7 Driver verbs

The verb table is pinned for v1 (decision #5 in [STATUS.md](STATUS.md)).
See the [driver README](../driver/README.md) for build instructions and the
supported forms of each implemented command.

| Verb | Purpose | State |
| --- | --- | --- |
| `dynamo init [--scaffold-script]` | Create a clean `Dynamo.toml` project. | Implemented ([../driver/](../driver/README.md)) |
| `dynamo check` | Validate the TOML manifest and referenced paths; invoke the data-plane validator when available. | Implemented |
| `dynamo build [--output-dir DIR] [PROJECT_DIR]` | Emit C11 operation descriptors, an operation builder and a structural verifier. | Implemented |
| `dynamo facet <analysis\|rewrite\|proof\|synthesis> [--name NAME] [PROJECT_DIR]` | Report normalised facet descriptors; `--run --contract PATH` invokes the selected backend. | Implemented |
| `dynamo verify --contract PATH [--name NAME] [PROJECT_DIR]` | Discharge a proof obligation and classify its verdict. | Implemented for explicit project JSON obligations |
| `dynamo verify --program PATH [--against CANDIDATE \| --rewrite PASS[,PASS...]] [PROJECT_DIR]` | Verify typed SSA; optionally compare a supplied candidate or apply a rewrite pipeline and emit a proved candidate. | Implemented for the [integer SSA subset](08-ssa-programs.md); comparison and rewriting are limited to bounded acyclic CFGs. Passes: `rooted-dce`, `const-fold`, `copy-prop` |
| `dynamo verify --stack-program PATH [--steps COUNT] [PROJECT_DIR]` | Verify a stack-VM program; optionally execute it within an instruction budget. | Implemented for the [straight-line i32 subset](09-stack-vm-programs.md) |
| `dynamo verify --register-program PATH [--steps COUNT] [PROJECT_DIR]` | Verify a register-VM program; optionally execute it within an instruction budget. | Implemented for the [checked i64 subset with direct control flow](10-register-vm-programs.md) |
| `dynamo bench [--plan]` | Plan or run the Mahak profile, only when explicitly requested. | Implemented |
| `dynamo doc [--output-dir DIR] [PROJECT_DIR]` | Emit Markdown reference documentation for the normalised IR. | Implemented |
