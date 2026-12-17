# ArchDL Language and Toolchain Specification

**Version:** 0.1-draft  
**Status:** Proposed design; not an implemented or ratified specification  
**Source suffix:** `.arch`  
**Canonical intermediate representation:** ArchIR  
**Project/package management:** Archer (separate specification)

## 1. Scope and terminology

ArchDL is a typed, modular architecture description language for digital computing devices. It describes existing designs, specifies new designs, and enables generation of architectural software and hardware artifacts from a common model. It is not a general-purpose application language, a transistor simulator, or automatically a complete replacement for a synthesis, place-and-route or compiler infrastructure.

The keywords MUST, MUST NOT, SHOULD and MAY express normative requirements of this proposed specification. Statements labeled future or illustrative do not assert implementation or vendor support.

Supported profiles:
- MPU: processors, scalar/vector cores, multiprocessors.
- MCU: embedded cores, system buses, memories, interrupts, peripherals, pin and clock trees.
- GPU: programmable execution and fixed-function blocks, lanes, workgroups, memory and synchronization.
- FPGA: logic and routing resources, configurable primitives, bitstream and placement constraints.
- DSP/NPU/accelerator: specialized execution, dataflow, arithmetic, storage and transfer.
- ASIC: digital logical structure, cells, connectivity and constraints.
- SoC: composition of cores, memories, interfaces, devices and clock/power domains.
- VM: abstract instruction machines, stacks, virtual registers and execution semantics.

ArchDL distinguishes **architecture** (architecturally observable behavior), **microarchitecture** (implementation strategy), **implementation** (concrete configuration), and **platform** (system integration). A target may expose multiple views at different abstraction levels.

An unavailable vendor detail MUST remain unknown, not be inferred simply because another device uses a similar model.

## 2. Design principles

1. A single semantic source for instructions; encoding, assembly and selection reference stable instruction identities.
2. ISA, implementation and ABI are independently reusable.
3. Bit widths, signed interpretation, endianness, units and effects are explicit.
4. Unknown, unsupported, implementation-defined, unspecified, undefined and illegal behavior are distinct.
5. Declarative descriptions are preferred; procedural semantic and transition bodies are bounded, typed and analyzable.
6. Source provenance, revision and coverage are machine-readable.
7. Symbolic and concrete evaluation share the same semantic core.
8. Functional, timing, RTL, and physical views have distinct guarantees.
9. Every artifact declares the model and capability level it requires.
10. Deterministic elaboration; no implicit network, host I/O, time, randomness or environmental dependence.
11. Extensibility uses versioned, typed schemas; unknown required features are errors.
12. Unsupported or incomplete data MUST NOT generate apparently complete authoritative artifacts.

## 3. Source organization

A compilation unit contains a package declaration, imports and declarations. Imports resolve to explicit module identities and resolved source roots supplied by an embedding caller, CLI or Archer. Local paths are not package identities.

```arch
package example.nimbus;
import common.bits as bits;
import example.bus::{Bus32, Response};

isa Nimbus32 { /* architectural model */ }
extension Mul32 extends Nimbus32 { /* optional feature */ }
microarchitecture N1 implements Nimbus32 + Mul32 { /* timing model */ }
abi NimbusABI for Nimbus32 { /* calling convention */ }
processor NimbusP1 {
    isa = Nimbus32 + Mul32;
    uarch = N1;
    abi = NimbusABI;
}
```

Source form is UTF-8. Identifiers are case-sensitive ASCII in v0.1; Unicode is permitted in strings and comments. Line comments use // and non-nesting block comments use /* ... */. Reserved words are not identifiers. Whitespace is insignificant outside strings. Strings use double quotes with conventional escapes; integers may be decimal, hexadecimal or binary with separators. No implicit textual macros. Semicolons end field assignments and simple statements.

A typical project may contain `Types.arch`, `Registers.arch`, `ISA.arch`, `Encoding.arch`, `Semantics.arch`, `Memory.arch`, `ABI.arch`, `uArch/`, `Platforms/`, `Backend/`, `Verification/` and `Tests/`. These names are conventions, not mandatory file locations.

### 3.1 Top-level declarations

| Declaration | Meaning |
|---|---|
| package, import | Namespace and dependency references |
| module | Reusable declaration group |
| type, const, fn | Pure reusable types, constants, functions |
| interface, protocol | Port, transaction and interaction contracts |
| isa, extension | Architectural contract and optional augmentation |
| microarchitecture | Implementation view for an ISA or accelerator |
| abi, objectformat | Software/ABI conventions |
| processor, microcontroller, gpu, fpga, dsp, npu, accelerator, vm | Device profile |
| peripheral, fabric, cell, cell_library | Reusable hardware/IP descriptions |
| component | Structural unit, parameterized logic or black box |
| soc, platform | System topology and integration |
| profile | Named feature/implementation/ABI selection |
| verification, tests | Machine-checkable claims and test suites |

Namespaces have a single definition per qualified name and declaration kind. Repeated declarations do not silently merge. Modules expose explicitly public definitions; private declarations are accessible within their module. Name resolution is lexical, then explicit imports; ambiguous unqualified references are errors. The elaborator detects dependency cycles among constants, types and structural instantiations; recursive functions and transition references require explicit supported semantics.

### 3.2 Composition and feature selection

An extension augments a base ISA by adding declarations and explicitly declared overrides to permitted extension points. An extension declares prerequisites, conflicts and version compatibility. It cannot silently alter an instruction's meaning or encoding. Overrides require an explicit base ID and a declared compatibility policy.

A profile selects architecture, extension set, microarchitecture, ABI, platform and parameters. Elaboration checks all constraints. Feature predicates are compile-time booleans. Unsupported feature combinations fail with a diagnostic. Incompatible ISA variants and ABIs can coexist as independently named targets but must not be mixed implicitly.

Parameterized definitions specialize by compile-time values. Values such as word width, vector length, number of lanes and bus width are typed. Infinite elaboration is rejected. Physical structures have explicit finite instance bounds; symbolic architectural vector lengths require a backend capable of supporting them.

## 4. Grammar kernel

The following EBNF is a proposed common grammar kernel, not an exhaustive grammar for every domain. Lexical productions and the domain-specific bodies are elaborated by domain schemas. Keywords in quotes are reserved.

```ebnf
unit         = package_decl, { import_decl }, { declaration } ;
package_decl = "package", qualified, ";" ;
import_decl  = "import", qualified, [ "as", identifier ], ";"
             | "import", qualified, "::", "{", identifier,
               { ",", identifier }, "}", ";" ;
qualified    = identifier, { ".", identifier } ;
declaration  = [ "pub" ], ( named_decl | const_decl | type_decl | function_decl ) ;
named_decl   = kind, identifier, [ parameters ], [ relation ], block ;
kind         = "module" | "isa" | "extension" | "microarchitecture"
             | "processor" | "microcontroller" | "gpu" | "fpga"
             | "dsp" | "npu" | "accelerator" | "vm" | "asic" | "soc"
             | "platform" | "peripheral" | "fabric" | "component"
             | "cell" | "cell_library" | "interface" | "protocol"
             | "abi" | "objectformat" | "profile" | "verification" | "tests" ;
relation     = ( "extends" | "implements" | "for" ), qualified,
               { "+", qualified } ;
parameters   = "<", parameter, { ",", parameter }, ">" ;
parameter    = identifier, ":", type, [ "=", expression ] ;
block        = "{", { member }, "}" ;
member       = assignment | domain_decl | declaration ;
assignment   = identifier, "=", expression, ";" ;
domain_decl  = domain_keyword, [ identifier ], [ relation ], domain_body ;
type_decl    = "type", identifier, "=", type, ";" ;
const_decl   = "const", identifier, ":", type, "=", expression, ";" ;
function_decl = "fn", identifier, "(", [ formal_list ], ")",
                "->", type, function_body ;
formal_list  = formal, { ",", formal } ;
formal       = identifier, ":", type ;
type         = qualified, [ "<", type_argument, { ",", type_argument }, ">" ]
             | "(", type, { ",", type }, ")" ;
```

Expression precedence from tightest to loosest: calls/index/member, unary, multiplication/division/remainder, addition/subtraction, shifts, bitwise AND/XOR/OR, comparisons, logical AND/OR. Conditional expressions require both branches. Comparisons are not implicitly chained. Exact schemas for domain bodies, expression productions, instruction statements and recovery are completion requirements for a production parser; the examples below establish the intended notation.

## 5. Type system

| Type | Meaning |
|---|---|
| Bool | Logical true/false, distinct from Bits<1> |
| Bits<N> | Fixed-width uninterpreted bit vector |
| UInt<N>, SInt<N> | Unsigned or two's-complement signed interpretation |
| Int, Nat | Arbitrary-precision elaboration-time integers |
| Float<F> | Floating format including exponent, precision, special values and rounding |
| Fixed<W,F,S> | Fixed-point representation |
| Addr<Space> | Address in a declared address space |
| Array<T,N>, Vec<T,N> | Fixed-size collection and lane-ordered vector |
| Tuple, struct, enum, union | Composite values and tagged variants |
| Ref<T> | Typed identity reference to a model entity, not an arbitrary host pointer |
| Operand<C> | Architectural operand constrained by operand class |
| Duration, Frequency, Energy, Power, Area, Voltage | Dimensioned quantities |
| Cycles<Domain> | Cycle count associated with a clock domain |
| Option<T> | Explicit optional value |
| Unknown<T> | Incomplete model datum with reason and provenance |

Type aliases can be transparent or nominal. By default distinct nominal types cannot be interchanged. Fixed bit widths must be positive compile-time values, or explicitly symbolic when a supported target permits them. Array bounds and defined bit slices are checked. Float operations require an explicit format, rounding and exception behavior; host floating behavior is never the default definition.

### 5.1 Bit semantics

- Bit 0 is the least significant bit of a vector. A slice `x[hi:lo]` is inclusive and must have hi >= lo.
- `concat(a,b)` puts a in higher bits. `zext<N>(x)`, `sext<N>(x)` and `trunc<N>(x)` are explicit.
- A contextually typed integer literal must fit the declared type. Runtime implicit narrowing is forbidden.
- Modular arithmetic on UInt<N>/SInt<N> yields width N. Mathematical widening, saturation and overflow flags are explicit operations. Bits<N> supports bitwise operations but must be interpreted before arithmetic.
- Comparisons on numerical values follow their signedness. Mixed signedness requires explicit conversion.
- Shift counts are nonnegative; logical shift by at least N yields zero; arithmetic right shift by at least N yields the sign fill. An ISA that masks or traps on counts specifies that behavior before the shift.
- Division by zero and exceptional signed division require a declared policy, not host-language behavior.
- Endianness governs the ordering of storage units, not the numbering of vector bits. Data and instruction endianness may differ.
- Type checking proves dimension compatibility; clocks from different domains are not interchangeable without explicit conversion.
- Unknown model data is not a runtime nondeterministic value, and cannot be coerced into a constant.

### 5.2 Evaluation modes

Elaboration functions are pure, terminating and deterministic. They cannot read arbitrary files or invoke subprocesses. Iteration over finite declared sets and bounded ranges is permitted. Runtime architectural semantics are effectful through explicit state accesses. Simulation transition processes may be long-lived; individual transition evaluation must terminate or report an explicit limit/unsupported construct. Formal backends must declare supported theories and bounds rather than silently approximate.

## 6. Domain catalogue

Every domain declaration is typed, cross-referenced and optional only when the target's claimed capabilities allow it.

### 6.1 Architectural state and machine contract

| Domain | Required information when present |
|---|---|
| Types | Widths, data formats, representations, rounding |
| Registers | Banks, aliases, overlaps, reset, access policies, zero registers |
| SysRegs | Control registers, fields, access and side effects |
| Operands | Register classes, immediate constraints, memory addressing |
| ISA | Instruction identities, variants, feature gates, operands, effects |
| Encoding | Length, bit fields, masks, constraints and decoder priority |
| Assembly | Mnemonic, grammar, operand printing/parsing, aliases, pseudo-ops |
| Semantics | State transitions, arithmetic, control flow, memory and traps |
| Memory | Address spaces, regions, units, endianness, alignment, permissions |
| MMU | Translation regimes, page formats, TLB interfaces and faults |
| MemModel | Events, atomicity, ordering, fences, scopes and allowed executions |
| Privilege | Modes, permissions and transitions |
| Exceptions | Cause, precision, ordering, saved state and return |
| Interrupts | Sources, vectors, masking, priorities and delivery |
| Extensions | Feature IDs, dependencies, conflicts, availability |
| Boot | Reset sequencing, entry state and initial memory mapping |
| Debug | Breakpoints, watchpoints, trace fields and debug access |
| Security | Access domains, isolation, privilege checks and security-state transitions |

### 6.2 Microarchitecture

| Domain | Required information when present |
|---|---|
| uArch | Implementation identity, feature support, execution organization |
| Pipeline | Stage graph, transition guards, capacities, backpressure and flush |
| MicroOps | Decomposition, internal data dependencies, fusion |
| ExecutionUnits | Supported operations, ports, capacities, latency |
| Rename | Physical registers, maps, allocation and recovery |
| Issue | Queue structure, arbitration, dispatch and issue rules |
| Retirement | Commit width, ordering and precise exception behavior |
| Speculation | Predicted state, rollback and visibility constraints |
| BranchPredictor | Functional prediction model and update policy |
| Hazards | RAW/WAR/WAW, structural conflicts, forwarding and stalls |
| Sched | Reservations, resource occupancy, latency edges, issue constraints |
| Cache | Geometry, replacement, write policy and latency model |
| Coherence | Agents, states, transactions and transitions |
| Prefetch | Trigger and resource policy |
| Timing | Clock domains, latencies, timing constraints and uncertainty |
| Power | Domains, state transitions, energy estimates and conditions |
| Performance | Counters, event definitions, metric units and aggregation |

### 6.3 Compiler and binary tooling

| Domain | Required information when present |
|---|---|
| ABI | Calling, stack, aggregate/data layout, preserved state, TLS |
| RegClasses | Legal register subsets, aliasing and allocation constraints |
| RegAlloc | Reserved sets, priorities, spill/reload contracts |
| Selection | Typed IR pattern matches, instruction sequences, predicates |
| Legalize | Legal operations/types and terminating transformation rules |
| Lowering | Control/data/aggregate lowering, call and intrinsic expansion |
| Intrinsics | Typed signatures, effects, feature and lowering requirements |
| Cost | Objective-specific costs: size, latency, throughput, energy |
| Rewrite | Guarded machine rewrites and proof or test obligations |
| Frame | Prologue, epilogue, stack slots and frame layout |
| Relocations | Field placement, symbol/addend/place expressions, overflow |
| Relaxation | Alternative encodings, range conditions and convergence |
| ObjectFormat | Section, symbol, machine ID and object-format bindings |
| Unwind | Frame and saved-register recovery information |
| Vectorize | Legal widths, masks, alignment and vector costs |
| DebugInfo | Architectural register numbers, address mappings and trace bindings |

### 6.4 SoC and MCU

| Domain | Required information when present |
|---|---|
| Components | Typed instances, parameters and ports |
| Interconnect | Bus/fabric topology, routing, width and arbitration |
| Protocols | Handshake, transactions, response, ordering, backpressure |
| IO | Memory-mapped and port-mapped operations |
| Peripherals | Register maps, fields, events, behavior, interrupts |
| DMA | Channels, request routing, descriptors and access rules |
| Pinout | Package pins, directions and electrical metadata |
| PinMux | Alternate functions, multiplexing and exclusions |
| ClockTree | Oscillators, PLLs, dividers, gates and constraints |
| Reset | Reset sources, domains, polarity and sequencing |
| PowerDomains | Isolation, retention, sleep and wake transitions |
| Flash | Layout, erase/program granularity and access rules |
| Board | External devices, wiring, address map and connector metadata |

### 6.5 GPU, DSP and accelerators

| Domain | Required information when present |
|---|---|
| SIMT | Execution groups, lane identities and active masks |
| Wavefront | Group width, reconvergence and scheduling |
| ExecutionTopology | Cores, compute engines, clusters and hierarchies |
| Divergence | Branch masking, reconvergence and per-lane effects |
| Workgroups | Dispatch geometry, group state, barriers and synchronization |
| Occupancy | Allocation quanta, limits and resource consumption |
| Coalescing | Mapping lane accesses to transactions |
| SharedMemory | Banks, address space, allocation and conflicts |
| Tensor | Matrix/accumulation shapes, lane mapping and formats |
| Texture | Coordinate, sampling and format rules |
| Graphics | Fixed-function stages, supported formats and transitions |
| Dataflow | Streams, channels, tiling and execution dependencies |
| Scratchpad | Explicit storage and movement constraints |
| Quantization | Scales, zero points, rounding and saturation |

### 6.6 FPGA/ASIC fabric

| Domain | Required information when present |
|---|---|
| Fabric | Grid or graph topology, coordinate and device variant |
| Tiles | Tile types, site locations and neighbors |
| Cells | Primitive ports, parameters, logic functions and timing arcs |
| LUT | Input order, truth-table layout, modes and configuration |
| FlipFlops | Clocking, reset, set, enable and initialization |
| Routing | Wires, switches, programmable interconnect points (PIPs), direction |
| ClockNetwork | Global/regional routes, buffers, restrictions |
| BRAM | RAM geometry, port modes, INIT and collision behavior |
| DSP | Hard-block arithmetic, widths, pipeline modes |
| HardIP | Black-box or detailed IP interfaces and resource constraints |
| IOB | Pin capabilities, IO banks, standards and differential pairs |
| Configuration | Configurable features, values and mutual exclusion |
| Bitstream | Frames/words, addresses, bit features, order, integrity and unknown/reserved bits |
| Placement | Site compatibility, occupancy, region constraints |
| Packing | Clusters, shared resources and legality |
| TechnologyMapping | Logical pattern to primitive implementation and cost |
| Physical | Technology cells, areas, pin geometries and timing metadata when available |

A programmable fabric is not required to define an ISA. A soft CPU implemented on an FPGA is a separate architecture/implementation composed with the FPGA device.

## 7. ISA and encoding example

Nimbus32 is fictional. It borrows a familiar fixed-length encoding style to illustrate the model, not to claim compatibility with any real architecture. The examples below are partial fragments of the proposed surface syntax.

```arch
package example.nimbus;

isa Nimbus32 {
    wordsize = 32;
    instruction_endian = Little;
    data_endian = Little;

    Types {
        type Word = Bits<32>;
        type UWord = UInt<32>;
    }

    Registers {
        bank GPR[32] : Word;
        readonly GPR[0] = 0;
        register PC : UInt<32> reset=0;
        alias SP = GPR[29];
    }

    Operands {
        class Gpr = reg(GPR);
        class Imm12 = immediate(SInt<12>);
    }

    Encoding RType : Bits<32> {
        field opcode : Bits<7> @ 6:0;
        field rd     : Bits<5> @ 11:7;
        field funct3 : Bits<3> @ 14:12;
        field rs1    : Bits<5> @ 19:15;
        field rs2    : Bits<5> @ 24:20;
        field funct7 : Bits<7> @ 31:25;
    }

    ISA {
        instruction ADD(rd: Gpr, rs1: Gpr, rs2: Gpr) {
            encoding RType {
                opcode = 0b0110011;
                funct3 = 0;
                funct7 = 0;
                rd = reg_index(rd);
                rs1 = reg_index(rs1);
                rs2 = reg_index(rs2);
            }
            asm "add {rd}, {rs1}, {rs2}";

            semantics {
                let a = as_uint(read(rs1));
                let b = as_uint(read(rs2));
                write(rd, as_bits(a + b));
            }
        }
    }

    Semantics {
        sequential_pc = PC + 4;
        zero_register_write = Ignore;
        illegal_instruction = trap(IllegalInstruction);
    }
}
```

The example's sequential PC update is a default only for instructions that do not override control flow or trap. Gpr is an operand class, not a value type. read and write resolve register views, aliases, permissions and zero-register policies. A register index encodes the register identity rather than its content.

### 7.1 Encodings

An encoding describes fixed bits, operand fields, reserved fields, length, fetch order, predicates and mappings. Field widths must match slices; overlapping allocations are rejected except explicitly shared fields with provable equality. Variable-length decode requires a length discriminator or documented deterministic decision procedure, including fetch failure semantics. Reserved bit policies distinguish required zero, required one, ignored, unallocated, and unknown.

For a simple fixed mask/value pattern, overlapping encodings exist when ((v1 XOR v2) AND m1 AND m2) equals zero, subject to operand and feature predicates. More complex predicates require satisfiability checking or an explicitly reported unknown result. Legal aliases and priority-based decoders must declare precedence and canonical identity; high-priority cases do not excuse accidental overlaps. The decoder returns instruction identity plus typed operands, illegal encoding, insufficient bytes or ambiguity/incomplete model. The encoder checks operand legality and relocatable expressions; it never silently truncates.

Round trips apply to legal encodings, with documented canonicalization for aliases and noncanonical bit patterns:
- Decode(Encode(instruction)) returns the canonical equivalent instruction.
- Encode(Decode(bytes)) reproduces original bytes only where the encoding is canonical or preservation mode retains the original representation.

## 8. Operational semantics and architectural effects

Architectural state comprises storage entities, register views, memory spaces, execution mode and other declared observable state. Instruction execution yields Normal, Trap, Halt, or a declared architectural outcome with typed effects. For concurrent systems, effects may be represented as events in an execution graph.

Statements include let (immutable local), var (local mutable value), if/else, match, bounded for, explicit atomic region, memory read/write, register read/write, branch, trap, return and declared nondeterministic choice. Function effects are classified pure, state-read, state-write, memory, control, synchronization, external or nondeterministic. Generators may reject unsupported effects.

Architectural commit and visible intermediate effects are explicit. A precise instruction ordinarily reads pre-state and stages updates for commit; subsequent reads within the instruction must specify whether they read staged or pre-state values if ambiguous. Faulting instructions discard staged effects unless the ISA explicitly defines partial or externally visible progress. Memory-mapped device actions, atomic memory operations and interrupts require an appropriate event/transaction model rather than pretending all external effects can be rolled back.

State update conflicts require an explicit sequencing/merge policy; default simultaneous conflicting writes are errors. Aliased registers share underlying storage and byte/bit mappings. Access semantics model read-only, write-only, write-one-to-clear, clear-on-read, reserved and privilege-dependent fields. Explicit undefined behavior is distinct from trap, arbitrary value, and an unavailable specification.

An instruction may describe loads and stores through typed operations such as:

```arch
semantics {
    let addr = address(Data, as_uint(read(base)) + sext<32>(offset));
    require_aligned(addr, 4) else trap(AlignmentFault);
    let value = load<Data, Bits<32>>(addr, order=Relaxed);
    write(rd, value);
}
```

Here alignment, translation, permissions and faults are resolved by the selected memory contract. Ordering and atomicity are not inferred from scalar width alone.

### 8.1 Memory model

An address space specifies addressing units, address width, endian policy, permitted operations, mapping and fault behavior. Regions may represent RAM, ROM, devices, virtual or unified spaces. Ambiguous overlapping mappings require explicit priority or disjoint conditions. Translation defines page table traversal, permission checks, faults and address-space context. Memory models define events (read, write, RMW, fence, synchronization), relations, scope and observable allowed executions. A sequential simulator is not proof of behavior under a weak memory model.

## 9. Microarchitecture and scheduling

A timing model may describe static scheduling without cycle-accurate simulation. A cycle model additionally defines all represented resource and process transitions, arbitration and stall/flush behavior. Performance estimates are conditional on model inputs; undocumented hardware behavior is marked unknown.

```arch
microarchitecture N1 implements Nimbus32 {
    uArch {
        execution = InOrder;
        issue_width = 2;
        retire_width = 2;
        unit ALU[2] { capacity = 1; }
        unit LSU[1] { capacity = 1; }
        unit MUL[1] { capacity = 1; }
    }

    Pipeline {
        stage Fetch    { capacity = 2; }
        stage Decode   { capacity = 2; }
        stage Execute  { capacity = 2; }
        stage Retire   { capacity = 2; }

        Fetch -> Decode -> Execute -> Retire;
    }

    Sched {
        model ADD {
            reserve one_of(ALU) @ [0,1);
            result rd available_after 1 cycles;
        }
    }
}
```

The pipeline graph above is structural only; it is not sufficient for cycle-accurate claims. A full transition model includes movement, ready/valid rules, arbitration, hazard checks, backpressure, exceptions and state recovery.

Scheduling entities include resources, alternative resources, reservation windows, operation latency, operand-specific read/write cycles, forwarding edges, issue slots, bundle constraints, instruction groups, serializing operations and barriers. Intervals are half-open in cycles from issue. For each cycle, overlapping resource reservations must not exceed capacity. An instruction with latency 4 and occupancy 1 can potentially be pipelined; latency does not imply a four-cycle reservation. Reciprocal throughput may be derived from reservations and issue constraints or declared as an observed metric with conditions. It is not universally equal to inverse latency.

Instruction scheduling consumes dependencies on values, aliases, side effects, memory ordering, control and resource constraints. The scheduler may use list scheduling, modulo scheduling or another algorithm; ArchDL provides the model and verifies resulting schedules, not a mandated algorithm.

## 10. Compiler contract

Selection rules match typed, effect-aware IR operations with predicates, outputs and explicit clobbers. Rules must preserve observable semantics (including exceptions, flags, memory effects and termination) under their stated conditions. A target declares the external semantic vocabulary (names, types, effects and version) for supported operations. The core does not presume all external compiler IRs share identical semantics.

```arch
Selection {
    rule Add32 {
        match add.mod.i32($a, $b) -> $out;
        require in_class($a, Gpr) && in_class($b, Gpr);
        emit ADD($out, $a, $b);
        binds $out : Gpr;
        cost { bytes = 4; }
    }
}
```

Rules may contain multi-instruction sequences, tied operands, immediates, implicit uses/defs and side conditions. Rewrites over effectful operations require valid ordering constraints; an e-graph receives only terms and equivalences whose effect model allows substitution. Legalization and rewriting must have explicit termination strategy or bounded failure. The rule engine must support reporting no applicable rule.

Register allocation uses register classes, alias masks, overlapping views, reserved and fixed registers, operand ties, early clobbers, caller/callee saves, legal spill sequences and subregister constraints. ABI describes argument/return location allocation, stack growth/alignment, aggregate layout, variadic behavior, call frames, TLS, unwind and object conventions. Register allocation is separate from physical register renaming.

Relocations declare target field mapping, addend policy, scaling/alignment, symbol/place expressions, signedness/overflow, link-time legality and relaxation alternatives. Object backends must declare the supported container and conventions. Full linker generation requires more than encoding descriptions.

## 11. RTL and structural hardware model

The structural layer contains typed component ports, signals, nets, instances, connections, clock/reset domains and processes. Each signal has a driver policy. Multiple drivers require an explicit resolution function. Combinational loops are errors unless explicitly modeled with supported fixed-point or analog abstractions. Sequential processes read pre-edge state and simultaneously commit next state on their declared edge; combinational assignments compute values from current signals. Cross-clock connections require declared synchronizers, handshakes or asynchronous interfaces.

```arch
component Counter<W: Nat = 8> {
    Port {
        in clk : Clock;
        in reset : Bool;
        in enable : Bool;
        out q : UInt<W>;
    }
    RTL {
        state count : UInt<W> reset=0;
        on rising(clk) {
            if reset {
                next(count) = 0;
            } else if enable {
                next(count) = count + 1;
            }
        }
        assign q = count;
    }
}
```

Unassigned next-state values hold their current state in sequential processes. This example has synchronous active-high reset. A synthesizable subset excludes unconstrained nondeterminism, unbounded structures, arbitrary host functions and unsupported types. Four-state electrical/simulation logic, if supported, uses an explicit type and resolution policy; ordinary Bits<N> remains two-state. Synthesis requires sufficient structural/transition information and technology constraints; abstract ISA semantics alone does not specify a real processor RTL.

## 12. FPGA model

The FPGA backend models configurable resources as a device graph, with shared definitions of tile types and instance-specific coordinates and features. Primitive semantics define how logical inputs, parameters, state and clocking yield outputs.

```arch
fpga ExampleFabric {
    Fabric {
        grid = (8, 8);
        tile LogicTile at every(grid);
    }
    Cells {
        cell LUT4 {
            input I : Bits<4>;
            output O : Bits<1>;
            parameter INIT : Bits<16>;
            semantics { O = INIT[as_uint(I)]; }
        }
    }
    Routing {
        wire Local0 : Bits<1>;
        wire Local1 : Bits<1>;
        pip Local0 -> Local1 {
            feature = RouteSelect;
        }
    }
    Configuration {
        feature RouteSelect : Bool;
    }
    Bitstream {
        map RouteSelect to tile_local_bit(0);
    }
}
```

This fictional fragment is intentionally incomplete; it lacks instance coordinate expansion, full site/PIP connectivity and stream format. A device bitstream generator needs an exact device configuration mapping, global address layout, reserved bit behavior, ordering and integrity rules. Unknown bits must not be guessed. Packing, placement and routing outputs require independent legality checks. Timing arcs and interconnect delay, if modeled, have units and operating conditions. Bitstream generation is enabled only for devices with complete required configuration data and applicable rights/provenance.

## 13. GPU, accelerator and MCU models

GPU models distinguish active lane masks, per-lane registers, group state, reconvergence, addressing, atomic scopes and barriers. For example, a 32-lane group may support masked vector operations; that alone does not describe occupancy, timing or the memory model. Resource consumption for occupancy is a function of allocation granularity, register usage, shared memory and hardware limits. Accelerator dataflow models specify token/transaction semantics, buffering, backpressure and arithmetic precision.

MCU models compose a core with address regions, memory-mapped peripherals, interrupt sources, clocks and reset. Peripheral descriptors include access width, register field bit positions, reserved bit policy, write/read side effects and reset values, not just offsets.

```arch
peripheral ExampleUART {
    Registers {
        register STATUS : Bits<32> offset=0x00 {
            field READY : Bits<1> @ 0:0 access=RO;
        }
        register DATA : Bits<32> offset=0x04 {
            field VALUE : Bits<8> @ 7:0 access=RW;
        }
    }
    Interrupts {
        source RX_READY;
    }
}
```

A register map is sufficient for headers only when address and access conventions are known; usable driver generation also requires protocol, initialization and behavior contracts. A functional peripheral simulation requires state transitions and events.

## 14. ArchIR

ArchIR is the canonical typed, resolved architecture representation, not a serialized parser AST. All generators consume ArchIR or versioned projections derived from it. IDs are stable within an artifact and qualified semantic names identify declarations across builds. Source spans and provenance are retained on declarations and facts. ArchIR consists of:

1. Entity table: modules, types, constants, interfaces and profiles.
2. Architectural storage and views: register files, aliases, memory spaces and state.
3. Instruction table: instruction ID, operands, variants, encodings, effects, assembly forms, feature predicates.
4. SemIR: typed expressions, control flow, effects, architectural commit and exception outcomes.
5. EncodeIR: masks, slices, operand bindings, predicates and decoding decisions.
6. MachineIR: resources, micro-ops, pipelines, schedules, hazards and timing facts.
7. ComponentIR: instances, ports, nets, protocols and clocks.
8. FabricIR: tiles, cells, wires, PIPs, features, constraints and bit mappings.
9. BackendIR: patterns, predicates, legalization, ABI, relocations and costs.
10. VerifyIR: properties, assumptions, proofs/tests and model bounds.
11. Metadata: units, profiles, capabilities, coverage, provenance and diagnostics.

SemIR may be represented as typed SSA with explicit effect tokens, branches, merges and event operations; it must preserve the operational semantics, not erase relevant memory ordering. RTL next-state transitions, graph structures and constraints remain appropriate specialized subrepresentations rather than forcing everything into SSA.

### 14.1 Interchange

A canonical JSON form is proposed for initial interchange; an optional versioned binary form may follow. The schema revision, feature capabilities, target, type IDs, references and semantic operations are explicit. Fixed bit vectors serialize as width plus hexadecimal bit pattern; arbitrarily large integers use decimal strings, so host JSON numeric precision is not required. Unordered sets have a defined canonical ordering; semantically ordered lists retain order. A deterministic UTF-8 canonical representation must specify key ordering, escaping and number representation before content hashes are stable across implementations. Source locations and reproducible semantic hashes can be stored in distinct sections; hash scopes must be versioned. Readers reject unknown required fields/ops and may preserve optional extension sections.

```json
{
  "schema": "archir/0.1",
  "target": "example.nimbus.Nimbus32",
  "capabilities": ["isa.encoding", "isa.functional.partial"],
  "instructions": [
    {
      "id": "example.nimbus.Nimbus32.ADD",
      "operands": ["rd", "rs1", "rs2"],
      "encoding": {"width": 32, "mask": "0xfe00707f", "value": "0x00000033"},
      "semantics_ref": "example.nimbus.Nimbus32.ADD.sem"
    }
  ]
}
```

This JSON is a fragment, not a complete conforming module; the example mask/value follows the RType instruction above. An actual module must include all referenced definitions, types and capability coverage.

## 15. Completeness, sources and provenance

ArchDL represents a fact with its value (or Unknown), conditions, origin, revision, and confidence/status. Origin includes document identifier, section/table/page, source revision/date, parser/importer version, optional content digest and applicable license information. Suggested statuses: documented, measured, reverse-engineered, inferred, user-authored, unknown. Conflicting claims remain visible; a profile selects an authoritative value only with an explicit resolution policy.

Coverage is per domain and per entity, not a single misleading completeness percentage. A capability declares prerequisites and scope, e.g. isa.encoding.partial, isa.functional.complete, scheduler.static.complete for a selected extension set, fpga.bitstream.partial. A tool MUST NOT claim complete if required facts are unknown. Estimates state assumptions, precision and tested conditions. Documentation and import artifacts preserve source and license metadata.

## 16. Verification and testing

Properties may include invariants, refinement, equivalence, timing constraints, coverage, deadlock freedom, structural legality and encoding unambiguity. Quantifiers specify types and domains. Assumptions are explicit. A verification report distinguishes proven, failed/counterexample, bounded-pass, unknown, timeout, unsupported and not-run. A bounded pass is not an unbounded proof. Every report identifies model hash, property ID, backend, assumptions, bounds and version.

```arch
verification NimbusChecks for Nimbus32 {
    invariant ZeroRegister {
        always GPR[0] == 0;
    }
    property AddCommutative {
        forall a, b : UInt<32> {
            a + b == b + a;
        }
    }
    property EncodeDecode {
        forall i : legal_instructions() {
            decode(encode(i)) == canonical(i);
        }
    }
}
```

This arithmetic property proves only modular arithmetic commutativity, not instruction equivalence with flags/traps; instruction-level equivalence compares complete observable effects under explicit preconditions.

Testing includes golden encodings/disassembly, negative operand tests, simulator traces, differential tests against independently authorized references, property-based tests, litmus tests, schedule validation, RTL comparison and FPGA netlist/configuration legality. Test reports preserve random seeds, target and inputs. Unknown reference results are not silently accepted as successful. Formal backends may use SMT bit-vector/array/floating-point theories, constraint solving or model checking with capability-specific limitations.

## 17. Compiler passes

1. Load: entry modules, explicit source roots, target/profile and supported schema.
2. Lex and parse: CST/AST with recoverable diagnostics and source spans.
3. Collect and resolve declarations: symbols, modules, imports, IDs.
4. Expand and elaborate: constants, parameterization, extension composition and feature selection.
5. Type and effect check: widths, address spaces, effects, dimensions, dataflow and bounds.
6. Validate architecture: duplicate/ambiguous encodings, alias consistency, memory mapping, ABI closure, resource and structural constraints.
7. Lower: semantic kernels, encoding tables, structural models and backend patterns into ArchIR.
8. Canonicalize: stable identities, ordering, versioned normalization and digests.
9. Verify: required capability checks, selected properties, structural and targeted analyzers.
10. Generate or simulate: selected consumers and artifacts with truthful coverage metadata.

Passes are independently callable through an embedding API, but dependencies are enforced. Diagnostics include stable codes, severity, source location, secondary spans, entity IDs and remediation when available. Error suppressions cannot promote an incomplete required model into complete. Warning promotion and fail-fast are caller policy. Structural checks are deterministic; solver timeout/unknown is a first-class result.

## 18. CLI (ArchDL core, not Archer)

```sh
archdl check Nimbus32.arch --target Nimbus32
archdl inspect Nimbus32.arch --target Nimbus32 --domain ISA
archdl compile Nimbus32.arch --target Nimbus32 --emit archir-json -o target.air.json
archdl gen target.air.json --kind assembler -o out/
archdl gen target.air.json --kind disassembler -o out/
archdl gen target.air.json --kind backend -o out/
archdl gen target.air.json --kind rtl --format verilog -o out/
archdl gen target.air.json --kind docs -o out/
archdl encode target.air.json --asm "add r1, r2, r3"
archdl decode target.air.json --hex "b3003100"
archdl simulate target.air.json --image program.bin --max-steps 10000
archdl verify target.air.json --property EncodeDecode
archdl test Nimbus32.arch --target Nimbus32
archdl schema --format json
```

The encode/decode example assumes rN assembly register names from an accompanying assembly grammar and little-endian bytes (ADD rd=1, rs1=2, rs2=3 gives 0x003100b3). The CLI is proposed, not shipped. Input imports may be resolved through explicit --source-root mappings or an embedding resolver. No package fetching in core. Tools return exit 0 success, 1 model/validation or test failure, 2 invocation error, 3 unsupported capability, 4 inconclusive verification, 5 I/O/internal error; diagnostic JSON is available independently. Simulator bounds and proof results have machine-readable outcomes.

## 19. Generator and embedding contracts

A consumer declares name/version, accepted ArchIR schema range, required capabilities, supported optional domains, target kinds, configuration schema, artifact types and determinism constraints. Generation takes a resolved target, immutable model, explicit options and an output sink. It returns artifacts plus diagnostics, coverage and source/model hashes. Consumers fail before publishing incomplete required outputs; partial results require opt-in and explicit labels. No generator may alter input architecture silently.

Recommended embedding interfaces: load, parse, resolve, elaborate, check, lower, query, verify, encode, decode, step, generate, serialize, deserialize. Define ownership, cancellation, diagnostic lifetime, version compatibility and resource limits in the implementation-specific API. A stable C ABI and language bindings are candidates, not mandated at v0.1.

Potential interfaces to external tools: assembler/disassembler table generators, compiler target/selection adapters, simulator models, SMT-LIB2 emitters, RTL HDL generators, FPGA device database exports, documentation, headers and debugger register maps. Producing a backend database is distinct from implementing every consumer algorithm. A generator targeting an external format must version its adapter and document losses.

Archer can wrap these APIs, supply resolved imports/profiles and orchestrate builds without becoming part of the ArchDL language semantics. Package manifest, registries, version resolution, lockfiles, caching and publication are explicitly deferred to the Archer specification.

## 20. Implementation phases and acceptance

| Phase | Deliverables and exit criteria |
|---|---|
| 0 — Language contract | Exhaustive grammar, token rules, type/effect semantics, diagnostic catalogue, canonical schema; grammar acceptance and rejection tests |
| 1 — ISA nucleus | Modules, types, registers, encoding, assembly and decoder/encoder; exhaustive tiny-machine round trips, overlapping encodings rejected |
| 2 — Execution | State/effect model, scalar memory, faults and functional simulator; reference traces and exception access tests |
| 3 — Compiler | Typed patterns, legalize, ABI, reg classes, relocation model; selection correctness tests and sample backend artifacts |
| 4 — Scheduling | Reservations, operand latencies, dependency constraints, scheduler validation; known conflict/forwarding cases |
| 5 — MCU/SoC | Components, buses, register maps, interrupts, clocks; validated address maps and header generation |
| 6 — RTL & fabric | Ports, transition model, fabric graph, configuration; small original FPGA model, packing/routing legality and bit mapping tests |
| 7 — GPU & accelerators | SIMT, mask and synchronization, dataflow, resource model; active-lane and barrier tests |
| 8 — Advanced assurance | Solver adapters, weak memory, refinement, timing/power models and external interchange; proof statuses and differential tests |
| 9 — Integration | Versioned API, selected consumers, documentation, Archer integration; reproducibility and capability-gating tests |

A useful first target is a small fictional fixed-width processor with independently designed golden vectors, followed by public architectures with source/license review. An FPGA should be a separate first-class test target, initially fictional and small, then real devices with sufficient accessible data. Do not equate public ISA documentation with access to exact proprietary microarchitectural or FPGA bitstream details.

## 21. Open design decisions

This draft selects a brace-delimited, Rust/C-like syntax, .arch source suffix, typed bit vectors, domain blocks, and an initial JSON ArchIR. These are design proposals rather than constraints supplied by the project owner. Before freezing v0.1, decide:
- The exhaustive grammar, keyword casing and concrete extension syntax.
- Semantic commit/event formalism and exact memory-model DSL.
- Canonical ArchIR serialization/hash procedure and schema evolution rules.
- Plugin/API ABI, implementation language and execution isolation.
- Exact synthesizable subset and semantics of clock/reset, unknown values and CDC.
- Which external backend schemas and devices are supported in the initial release.
- The division of responsibilities between ArchDL generators and downstream optimization, linking, synthesis and placement/routing tools.

This document is a foundational language/toolchain requirements specification. It intentionally does not claim the illustrative snippets already parse or run, nor that any vendor architecture is implemented. A complete formal grammar, executable semantics, schemas and test corpus are subsequent engineering deliverables.
