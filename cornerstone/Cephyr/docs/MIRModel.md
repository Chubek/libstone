# Cephyr's Sea-of-Nodes MIR

Build the native model from the checked acsem document:

```sh
perl scripts/acsem/acsem.pl --emit json cornerstone/Cephyr/MIR.acsem -o MIR.json
python3 cornerstone/Cephyr/cmake/generate_mir_model.py MIR.json CephyrMIRModel.hpp
```

Include `CephyrMIRModel.hpp`. The header uses C++20 and defines
`cephyr::mir`. `lookup_opcode(wire_name)` and `opcode_info(Opcode)` return
`const OpcodeInfo*`, or null for unsupported operations. The descriptor fields
are `opcode`, `name`, `result` (`none|required|optional`), `fixed_inputs`,
`payload` (`none|word|symbol|call|return_value`), `effects`, and `successors`.
`is_ordered()`, `is_terminator()`, and `accepts_inputs(count)` are helpers.
Wire names are unchanged; the C++ members for alternative tokens and `const`
are `and_`, `or_`, `xor_`, and `const_`. Use `lookup_value_type` and
`value_type_name` for wire types.

### Graph storage

One `Graph` represents one function. The integration layer retains the
function name, result signature, locals, and module metadata for serialization.
`Graph::nodes`, `inputs`, `blocks`, and `successors` are flat vectors; references
are indices, so node insertion order does not constrain graph edges. Use
`Graph::add_node(Node)`, `Graph::add_inputs(span)`, and
`Graph::input_slice(InputRange)` (the latter returns an optional span), or
resize/populate the vectors directly to reserve forward references.

* `Node` fields: `kind`, `block`, `opcode`, `type`, `value`, `inputs`,
  `immediate`, `symbol`. The `value` stores an SSA value tag independent of
  its `NodeId`; lowering assigns compact wire IDs separately. Defaults are
  `no_value`, `ValueType::void_`, and
  `Opcode::invalid` when not applicable. `immediate` is a native `uint64_t`;
  `symbol` is an owning string. For calls put the indirect callee first (when
  applicable) in the data inputs; call arguments follow it in wire order.
* `Input { NodeId source, EdgeKind kind }` has `data`, `control`, or `effect`
  kind. Data positions are significant. An `InputRange { first, count }`
  is a slice of `Graph::inputs`, not of `Graph::nodes`.
* `Graph::start` names the single `NodeKind::start` node. ABI arguments are
  `NodeKind::parameter` with `block == no_block` and a control input from
  the start. Their `value` IDs give the argument order. All other nodes belong
  to a block.
* `Block { region, terminator, parameters }` has one `NodeKind::region` and
  one `NodeKind::terminator` (`br`, `cbr`, `ret`, or `trap`). `parameters`
  is a range of data references to its `NodeKind::parameter` nodes, in
  block-argument order. The first block is the function entry. Each region
  receives a control and an effect edge from each predecessor terminator
  (or start for entry).
* `Successor { terminator, target, arguments }` is a CFG edge. For a `cbr`
  append true before false, including when both target the same block.
  `arguments` is a range of data references, in destination parameter order.
  A terminator's own data inputs hold only its condition or return value.
* Each block parameter, operation, and terminator has a control input from
  its block region. Ordered operations form one effect chain from the
  region through all ordered operations in original order to the terminator.
  Do not put an effect edge on a pure operation.

`schedule(const Graph&)` in `cephyr/mir_schedule.hpp` returns an optional
vector of per-block operation IDs in deterministic data/control/effect
dependency order, or empty on invalid/missing dependencies. Serialize only a
successful schedule, then apply the Archon validation appropriate to the
backend. `OpcodeInfo` is graph/operand metadata, not an equivalence proof;
an unknown or unproved rewrite must not run. “Pure” alone does not authorize
reassociation, speculation, or deletion.

Cephyr uses this graph by default for C code generation. The
[optimization and lowering catalogs](../mir/README.md) are compiled into the
compiler. `--mir-opt` enables the integer rewrite catalog; `--no-mir-opt` (the
default) still runs the five lowering stages and emits Archon MachineIR v1.

The standalone `--emit cpp` acsem backend is a bounded command-line interpreter,
not a graph library. Its descriptor result protocol can be tested with
`--term 'DescribeOpcode(call_indirect())'`, which gives
`completed token:optional 1 token:call token:call 0`. Compilation does not run
this interpreter and does not inherit its 32-bit values or term/depth limits.

When Archon adds a wire operation, add its nullary `Opcode` constructor and
descriptor rule in `MIR.acsem`. The five descriptor fields are listed next to
the rules. Each currently supported payload is either absent, a 64-bit word,
a symbol, a symbol followed by variadic data inputs, or the optional return
value. Extend the projection and wire writer together for a new payload shape.
Classify operations with observable effects or non-total behavior as ordered;
new operations do not enable any rewrite on their own.

Run `python3 cornerstone/Cephyr/tests/test_mir_model.py` to check the
descriptor table against Archon's native wire operations and to compile and
test both the generated native header and the standalone acsem C++ interpreter.

## Verification contracts

The MIR verifier enforces five structural contracts. Each rejection names
exactly one contract through a stable code, so a consumer can branch on the
code instead of the message text. The codes are declared in
`src/mir_verify.h` as `CephyrMIRContract` and are never reused or renamed.

| Code | Contract |
| ---- | -------- |
| `mir.contract.block-shape` | A block owns exactly one region and exactly one terminator, and no region or terminator node is unclaimed. |
| `mir.contract.terminator-arity` | Terminator data-input arity matches its opcode: `br` = 0, `cbr` = 1, `ret` <= 1, `trap` = 0. |
| `mir.contract.block-parameters` | The block parameter count equals the length of its parameters range, every entry is a distinct parameter node of that block, and the entry block has none. |
| `mir.contract.effect-chain` | Ordered operations form one effect chain from the region through every ordered operation to the terminator; pure operations carry no effect edge. |
| `mir.contract.successor-arity` | A successor's argument count equals the destination block's parameter count. |

### Where each contract is checked

The Sea-of-Nodes graph is the authoritative representation, so
`cephyr::mir::verify_contracts(graph, &diagnostic)` in `src/mir_verify.h`
checks all five contracts and reports the failing contract, block and node.
It is header-only and available wherever the generated `CephyrMIRModel.hpp`
is on the include path; it does not replace `schedule()`, which still returns
only an empty optional.

The Archon wire model (`ArchonMIRModule`) has no region nodes and no explicit
effect edges: block ownership and the effect chain are implicit in block and
instruction order. `cephyr_mir_check_contracts(module, &violated, &diagnostic)`
therefore checks `block-shape` (exactly one known terminator per block),
`terminator-arity`, `block-parameters` and `successor-arity`, and reports
`effect-chain` as satisfied by construction. `archon_backend_compile_ex` runs
these checks before the SSA verifier, so `cephyr_verify_mir`,
`cephyr_visit_mir`, the rewrite paths and the driver all reject a malformed
wire module with the contract name in the diagnostic.

Two limits are explicit rather than approximated:

* The wire format cannot express a second region or a second terminator for a
  block, nor a misplaced effect edge. Those violations are only detectable on
  the graph, which is why the graph entry point exists.
* The wire model stores a parameters pointer plus a count, not a range with an
  independent length. A count that disagrees with the allocation is therefore
  not detectable from the module; `block-parameters` checks the pointer, the
  value range, distinctness, ABI-parameter aliasing and the entry block.

`python3 cornerstone/Cephyr/tests/test_mir_verify_contracts.py` compiles both
entry points against the real sources, rejects one malformed input per
contract, and accepts well-formed graphs and modules.

### Rewrite pass catalogue

The passes below are the complete set declared by `mir/*.mirpass`. The
identity allowlist in `mir/compile_catalog.py` (`IDENTITIES`) is **closed and
fully consumed**: every allowlisted `(opcode, match)` pair is already claimed
by exactly one pass, so adding a `.mirpass` rule without extending that
allowlist is rejected by the generator with `unsupported identity` (new
equation) or `duplicate match` (existing equation).

| Pass | Level | Rule | Fires from C source |
| --- | --- | --- | --- |
| `add-zero` | 1 | `add` `RhsZero`/`LhsZero` → `Lhs`/`Rhs` | no — folded before MIR |
| `sub-zero` | 1 | `sub` `RhsZero` → `Lhs` | no — folded before MIR |
| `sub-self` | 1 | `sub` `SameOperands` → `Zero` | no — see below |
| `mul-one` | 1 | `mul` `RhsOne`/`LhsOne` → `Lhs`/`Rhs` | no — folded before MIR |
| `mul-zero` | 1 | `mul` `RhsZero`/`LhsZero` → `Zero` | no — folded before MIR |
| `div-s-one` | 1 | `div_s` `RhsOne` → `Lhs` | **yes** |
| `div-u-one` | 1 | `div_u` `RhsOne` → `Lhs` | yes (not exercised by the C test) |
| `rem-s-one` | 1 | `rem_s` `RhsOne` → `Zero` | **yes** |
| `rem-u-one` | 1 | `rem_u` `RhsOne` → `Zero` | yes (not exercised by the C test) |
| `and-all-ones` | 1 | `and` `RhsAllOnes`/`LhsAllOnes` → `Lhs`/`Rhs` | **yes** |
| `and-self` | 1 | `and` `SameOperands` → `Lhs` | no — see below |
| `and-zero` | 1 | `and` `RhsZero`/`LhsZero` → `Zero` | no — folded before MIR |
| `or-all-ones` | 1 | `or` `RhsAllOnes`/`LhsAllOnes` → `AllOnes` | yes (not exercised) |
| `or-self` | 1 | `or` `SameOperands` → `Lhs` | no — see below |
| `or-zero` | 1 | `or` `RhsZero`/`LhsZero` → `Lhs`/`Rhs` | no — folded before MIR |
| `xor-self` | 1 | `xor` `SameOperands` → `Zero` | no — see below |
| `xor-zero` | 1 | `xor` `RhsZero`/`LhsZero` → `Lhs`/`Rhs` | no — folded before MIR |
| `ashr-zero-count` | 1 | `ashr` `RhsZero` → `Lhs` | **yes** |
| `lshr-zero-count` | 1 | `lshr` `RhsZero` → `Lhs` | yes (not exercised) |
| `shl-zero-count` | 1 | `shl` `RhsZero` → `Lhs` | **yes** |
| `eq-self` | 1 | `eq` `SameOperands` → `One` | no — see below |
| `slt-self` | 1 | `slt` `SameOperands` → `Zero` | no — see below |
| `ult-self` | 1 | `ult` `SameOperands` → `Zero` | no — see below |
| `fold-bitwise` | 2 | `and`/`or`/`xor` `BothConstants` → `Fold` | yes (constant-only code) |
| `fold-integer-comparisons` | 2 | `eq`/`slt`/`ult` `BothConstants` → `Fold` | yes (constant-only code) |
| `fold-shifts` | 2 | `shl`/`lshr`/`ashr` `BothConstants` → `Fold` | yes (constant-only code) |
| `fold-unchecked-division` | 2 | `div_s`/`div_u`/`rem_s`/`rem_u` `BothConstants` → `Fold` | yes (constant-only code) |
| `fold-wrapping-arithmetic` | 2 | `add`/`sub`/`mul` `BothConstants` → `Fold` | yes (constant-only code) |

"Folded before MIR" means the C frontend/HIR already reduces the expression,
so no arithmetic node reaches the rewrite pass and the rule is a no-op on C
input. It still applies to hand-written or externally supplied MachineIR.

**`SameOperands` reachability.** The C frontend emits a distinct `load` per
textual use of a variable, and no CSE runs before the rewrite pass. The two
SSA operands of `x - x` are therefore different nodes, `same_operands` is
false, and `sub-self`, `and-self`, `or-self`, `xor-self`, `eq-self`,
`slt-self` and `ult-self` do not fire on C source. They are correct and
available for MachineIR that genuinely reuses one SSA value, but they are not
currently reachable through the C compilation path. Making them reachable
requires CSE (or load re-use) ahead of the rewrite pass; that is a pipeline
change, not a catalog change.

`python3 cornerstone/Cephyr/tests/test_mir_passes_new.py` asserts all of the
above against the real driver: the five reachable rules must remove their
node, distinct operands and non-identity constants must not be folded, and the
allowlist must stay fully consumed.
