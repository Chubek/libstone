"""Curated inventory of the top-level libstone Pebbles.

Data only. `scripts/pebbles_worker.py` audits these records and emits PEBBLES.yaml.
A Pebble is a root directory whose name ends in "stone" (see the root README).
"""

# A creed is a Pebble's governing commitment: the invariant it will not trade
# away for convenience. It is not a build layer, a dependency direction or a
# maturity level.
CREEDS = [
    {
        "id": "specification-first",
        "name": "Describe once, generate many",
        "tenet": "The specification is authoritative; every generated artefact is derived and replaceable.",
    },
    {
        "id": "representation-independence",
        "name": "An IR is a contract",
        "tenet": "A representation is a typed, verifiable contract, not a compiler's private data structure.",
    },
    {
        "id": "semantics-preserving-transformation",
        "name": "No rewrite without a precondition",
        "tenet": "A transformation states what it preserves, and a rejected transformation leaves the input untouched.",
    },
    {
        "id": "conservative-reasoning",
        "name": "Unknown is a result",
        "tenet": "An incomplete analysis returns an explicit unknown; it never silently becomes a false fact or a zero.",
    },
    {
        "id": "executable-semantics",
        "name": "The model must run",
        "tenet": "A runtime model is executable, and the boundaries of what it guarantees are stated with it.",
    },
    {
        "id": "bytes-are-the-contract",
        "name": "The object file is ground truth",
        "tenet": "Encodings, sections, symbols and relocations are the authority; a higher-level view is derived from them.",
    },
    {
        "id": "stable-boundaries",
        "name": "Interop is a versioned surface",
        "tenet": "A foreign boundary is declared, checked and versioned; it is never inferred from a name.",
    },
    {
        "id": "evidence-over-intuition",
        "name": "Measure, then claim",
        "tenet": "Costs, regressions and rankings come from recorded sessions with explicit uncertainty.",
    },
]

COMPLETION_LEVELS = {
    "mature": "Implemented, tested, documented and integrated into the aggregate build.",
    "functional": "Implemented and tested, with documented limits and explicit scope contracts.",
    "partial": "Substantial implementation with explicit gaps or option-gated subsystems.",
    "scaffold": "Specification, examples or an empty directory; no implementation yet.",
}

PEBBLES = [
    {
        "id": "cornerstone",
        "path": "cornerstone/",
        "creed": "specification-first",
        "summary": (
            "Standalone language and toolchain generators: architecture descriptions, AST "
            "generators, language-tool synthesis, scannerless parser generation, a C11 compiler "
            "driver, staged DSL emission, a graphics DSL, virtual machines, and Dynamo's IR "
            "synthesis toolkit."
        ),
        "entrypoint": "cornerstone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "Nine of the ten subprojects are implemented with their own READMEs, tests and "
                "examples. Dynamo is a specification and example corpus, and Leviathan is an empty "
                "placeholder; Cephyr documents a C11 subset with explicit gaps."
            ),
            "evidence": ["cornerstone/README.md", "cornerstone/Archon/README.md", "cornerstone/Cephyr/README.md"],
            "gaps": ["Dynamo driver and ldynamo are planned", "Leviathan has no contents"],
        },
        "features": [
            "Architecture descriptions compiled to an ASIR database (Archon)",
            "ASDL-driven C11 AST, visitor and runtime generation",
            "LLSynth language-tool generation in Python, C and C++",
            "Aurocks scannerless parser generation with GLR and LR analysis",
            "Cephyr C compiler driver over Archon machine IR",
            "Amalgam8 staged DSL emission of header-only C11 APIs",
            "MetaVect verified MVIR with SVG and EPS backends",
            "ArchVirt machine profiles and headless virtual hardware",
            "Dynamo specification of multi-level IR synthesis and four semantic facets",
        ],
        "usages": [
            {
                "name": "Compile an architecture description",
                "description": "Check and compile an ISA specification, then assemble an instruction.",
                "example": "cd cornerstone/Archon && python3 -m archon compile stdspec/riscv/rv32i.arch -o rv32i.archdb && python3 -m archon asm rv32i.archdb 'add x1, x2, x3'",
            },
            {
                "name": "Generate a language tool",
                "description": "Validate and emit an interpreter from a .llsynth specification.",
                "example": "cornerstone/LLSynth/scripts/llsynth.pl --check --mode=interpret tiny.llsynth && cornerstone/LLSynth/scripts/llsynth.pl --mode=interpret -T python3 -o tiny.py tiny.llsynth",
            },
            {
                "name": "Build a parser generator",
                "description": "Configure the native Aurocks generator as a standalone component.",
                "example": "cmake -S cornerstone/Aurocks -B build-aurocks && cmake --build build-aurocks --parallel",
            },
        ],
        "depends_on": ["firestone", "sandstone", "yellowstone", "headstone"],
        "consumed_by": ["flintstone", "moonstone/mahak", "cornerstone/Dynamo"],
        "docs": ["cornerstone/README.md", "cornerstone/Archon/README.md", "cornerstone/Amalgam8/README.md"],
        "components": [
            "Archon", "ASDL", "LLSynth", "Aurocks", "Cephyr", "Amalgam8",
            "MetaVect", "ArchVirt", "Dynamo", "Leviathan",
        ],
    },
    {
        "id": "headstone",
        "path": "headstone/",
        "creed": "specification-first",
        "summary": (
            "Header-only foundations for the languages libstone is written in: CCAMR, a "
            "Lua-compatible runtime with directives, gradual typing and multi-format AST "
            "serialisation, and SMTLIB2, an SMT-LIB2 script surface with bounded solving. "
            "Dynamo uses them as its specification and obligation languages."
        ),
        "entrypoint": "headstone/CMakeLists.txt",
        "completion": {
            "level": "functional",
            "assessment": (
                "Both components have CMake targets, tests, examples and their own documentation "
                "sets; CCAMR's meta, ppx, typing and AST sinks, and SMTLIB2's session, reader, "
                "typed command layer and solver fragments, are documented and exercised."
            ),
            "evidence": ["headstone/CMakeLists.txt", "headstone/CCAMR/README.md", "headstone/SMTLIB2/README.md"],
            "gaps": ["Dynamo's ldynamo host embedding is planned"],
        },
        "features": [
            "CCAMR: Lua-compatible lexer, parser, semantic IR, verifier, bytecode and interpreter",
            "CCAMR meta/ppx: S-expression, JSON, YAML and BSON AST serialisation to file, mmap or buffer sinks",
            "CCAMR directives: {!Name#target:(params)} annotations that survive serialisation",
            "CCAMR gradual typing: typing.NewTerm for carried, unjudged semantic hints",
            "CCAMR functools, CSP, coroutines, GC and standard library",
            "SMTLIB2: S-expression reader, typed script layer, Session and bounded Boolean/QF_BV/QF_LIA fragments",
            "SMTLIB2: refutation certificates, assumption cores and incremental checks",
        ],
        "usages": [
            {
                "name": "Embed the Lua-compatible runtime",
                "description": "Run a Lua chunk from C++ with no linked runtime library.",
                "example": '#include <ccamr/ccamr.hpp>\nauto result = ccamr::run("local t = {1, 2, 3}; return math.max(t[1], t[3]) * 14");',
            },
            {
                "name": "Query a solver session",
                "description": "Execute an SMT-LIB2 script and print its responses.",
                "example": '#include <smtlib2/smtlib2.hpp>\nsmtlib2::Session s;\nfor (const auto& r : s.execute("(declare-const p Bool) (assert (not p)) (check-sat)")) std::cout << r.text;',
            },
            {
                "name": "Serialise a facet AST",
                "description": "Dynamo reads the CCAMR AST stream as the ground zero of a semantic facet.",
                "example": "cornerstone/Dynamo/examples/01-linear-3ac/facets/analysis.threeaddr.lua",
            },
        ],
        "depends_on": ["third_party/"],
        "consumed_by": ["cornerstone/Dynamo", "novostone/PCC", "wetstone", "cornerstone/Amalgam8"],
        "docs": ["headstone/CCAMR/README.md", "headstone/CCAMR/docs/meta.md", "headstone/SMTLIB2/README.md"],
        "components": ["CCAMR", "SMTLIB2"],
    },
    {
        "id": "firestone",
        "path": "firestone/",
        "creed": "representation-independence",
        "summary": (
            "A dependency-free, header-only C++17 compiler construction library: IR graphs, CFG "
            "and SSA variants, CPS/ANF/RVSDG, term and graph rewriting, equality saturation, type "
            "and semantic checking, bytecode VMs, big-number arithmetic, instruction selection, "
            "scheduling, register allocation, lexing and parsing."
        ),
        "entrypoint": "firestone/Firestone.hpp",
        "completion": {
            "level": "mature",
            "assessment": (
                "Twenty-plus components ship with an installed CMake package, independently "
                "compiled headers, a broad CTest suite and documented component behaviour; it is "
                "consumed by Flintstone, Blackstone, Wetstone and the aggregate build."
            ),
            "evidence": ["firestone/README.md", "firestone/CMakeLists.txt", "firestone/tests/"],
            "gaps": [],
        },
        "features": [
            "Stable-node-ID graphs, CFG, dominance, loops, SCCs and DOT output",
            "Untyped/typed 3AC, triplets, quadruplets, SimpleSSA, GatedSSA, MemorySSA",
            "Data/value/program dependence graphs, interference graph and call graph",
            "ANF, CPS, sea-of-nodes and RVSDG representations",
            "Term rewriting, bounded string rewriting and hash-consed graph reduction",
            "EGraphs, congruence closure, e-matching and minimum-cost extraction",
            "Selection, scheduling, twenty register-allocation methods, lexer/parser generation",
            "Stack/register bytecode VMs, checked arithmetic, concurrency, compute/gfx adapters",
        ],
        "usages": [
            {
                "name": "Link an IR-only umbrella",
                "description": "Consume the installed package from a compiler project.",
                "example": "find_package(Firestone 0.1 CONFIG REQUIRED COMPONENTS ir rewrite eqsat)\ntarget_link_libraries(my_compiler PRIVATE Firestone::firestone)",
            },
            {
                "name": "Build and test the component",
                "description": "Configure the standalone component and run its regression suite.",
                "example": "cmake -S firestone -B build -DCMAKE_BUILD_TYPE=Debug && cmake --build build --parallel && ctest --test-dir build --output-on-failure",
            },
            {
                "name": "Use a graph in a rewrite kernel",
                "description": "Blackstone's adapter verifies a SimpleSSAGraph before committing a kernel's change.",
                "example": 'auto result = runtime.run("strength_reduction", graph, blackstone::IntegerSemantics::Modular);',
            },
        ],
        "depends_on": [],
        "consumed_by": ["flintstone", "blackstone", "wetstone", "limestone", "cornerstone/Dynamo"],
        "docs": ["firestone/README.md", "firestone/docs/LibDSL.md"],
        "components": [
            "libir", "librewrite", "libtrs", "libeqsat", "libcps", "libvm", "libisel",
            "libisched", "libregalloc", "liblr", "libdsl", "libtype", "libsema", "libmemory",
            "libobject", "libcompute", "libgfx", "libconcurrency", "libintrin", "libbignum", "libloop",
        ],
    },
    {
        "id": "flintstone",
        "path": "flintstone/",
        "creed": "representation-independence",
        "summary": (
            "A C++20 multi-level IL framework with parametric dialects, types, passes, targets, a "
            "C ABI and a textual IL tool. It reuses Firestone SSA/CFG/VMs, Blackstone rewrite "
            "kernels, Limestone scheduling and allocation, Sandstone encodings and XBind bindings, "
            "and collects them in the Flintstone SDK."
        ),
        "entrypoint": "flintstone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "Dialects, targets, verified lowering, a C ABI, a CLI and a 12-chapter manual are "
                "implemented and tested; native instruction selection and ABI lowering remain "
                "explicit target adapters rather than inferred from an ISA name."
            ),
            "evidence": ["flintstone/README.md", "flintstone/manual/README.md", "flintstone/tests/"],
            "gaps": ["Target adapters are explicit; no universal native target inference"],
        },
        "features": [
            "Parametric dialects: arith, cf, func, mem, math, vector, tuple, ptr, atomic, vm",
            "Verified high-to-core-to-VM lowering and standard-library imports",
            "Targets: vm/vm-stack bytecode, generic Sandstone bridge, x86-64/aarch64/riscv64",
            "Firestone selection/scheduling/regalloc plans for pure scalar single-block functions",
            "C ABI and a collective SDK CMake package for downstream consumers",
            "Textual IL tool with optimisation and run modes",
        ],
        "usages": [
            {
                "name": "Run an IL program",
                "description": "Optimise and execute an affine example with an argument.",
                "example": "flintstone -O --run affine --arg 10 flintstone/examples/affine.flint\n# 42",
            },
            {
                "name": "Consume the collective SDK",
                "description": "Link the configured Libstone libraries through one package.",
                "example": "find_package(Flintstone CONFIG REQUIRED)\ntarget_link_libraries(my_tool PRIVATE Flintstone::sdk)",
            },
        ],
        "depends_on": ["firestone", "blackstone", "limestone", "sandstone", "tourchstone", "novostone", "moonstone"],
        "consumed_by": ["cornerstone/Dynamo", "wetstone"],
        "docs": ["flintstone/README.md", "flintstone/manual/README.md", "flintstone/manual/12-collective.md"],
        "components": ["dialects", "frontend", "pass", "stdlib", "targets", "tools", "manual"],
    },
    {
        "id": "limestone",
        "path": "limestone/",
        "creed": "representation-independence",
        "summary": (
            "Late-stage compiler framework: target metadata, instruction selection, scheduling, "
            "register allocation, equality saturation, binary translation, metatracing and "
            "machine-level IR through explicit adapters, plus VMWeave Lua-to-C VM generation and "
            "WebAssembly Core 2.0 encoding/decoding utilities."
        ),
        "entrypoint": "limestone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "A 22-chapter manual, CLI workflows, C/C++/Python embedding and a broad test suite "
                "cover the subsystems; the full backend needs compatible vendored Equinox-NG and "
                "EkippX snapshots, which are explicit configuration inputs."
            ),
            "evidence": ["limestone/README.md", "limestone/manual/README.md", "limestone/IMPLEMENTATION.md"],
            "gaps": ["Native FFI and persistent cache are option-gated", "Compatible vendor snapshots are required for the complete backend"],
        },
        "features": [
            "Metacode infobank, Tunah, Unisel/Limeburg, Schedrow and RegTL pipeline",
            "MachineIR exchange, Bin2Bin encoding and ELF object emission",
            "TraceML metatracing frontend, CESK-Theta loop-tracing runtime and C99 backend",
            "Exolayer native C ABI/FFI boundary and VMWeave Lua-to-C VM generation",
            "Satie/e-graph equality saturation and bounded term optimisation",
            "wasmutils: WASM Core 2.0 encoding, decoding, interpretation and ANSI C90 emission",
        ],
        "usages": [
            {
                "name": "Evaluate a TraceML program",
                "description": "Evaluate a closed lambda application through the CLI.",
                "example": "printf '%s\\n' '((lambda x (add x 2)) 40)' | build/limestone-cli --evaluate\n# 42",
            },
            {
                "name": "Compile a UMD graph",
                "description": "Select instructions from an explicit machine description.",
                "example": "build/limestone-cli --compile-umd --selector burs limestone/tests/fixtures/arithmetic-includes.umd",
            },
            {
                "name": "Emit a MachineIR region",
                "description": "Write a structured region contract instead of a textual listing.",
                "example": "printf '%s\\n' '(add 20 22)' | build/limestone-cli --machineir-json -o answer-region.json",
            },
        ],
        "depends_on": ["firestone", "sandstone", "yellowstone", "third_party/"],
        "consumed_by": ["flintstone", "cornerstone/Dynamo"],
        "docs": ["limestone/README.md", "limestone/manual/README.md", "limestone/manual/03-first-programs-and-workflows.md"],
        "components": ["metacode", "tunah", "unisel", "limeburg", "schedrow", "regtl", "bin2bin", "traceml", "vmweave", "exolayer", "wasmutils"],
    },
    {
        "id": "blackstone",
        "path": "blackstone/",
        "creed": "semantics-preserving-transformation",
        "summary": (
            "A Lua optimisation-kernel catalog with an lrewrite execution interface. Kernels "
            "declare their identity, IR, phase, analysis requirements, preservation contract and "
            "transformation; C/C++ hosts discover kernels and provide execution contexts."
        ),
        "entrypoint": "blackstone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "191 executable kernels (71 original plus 120 extended integer SSA rewrites), a "
                "catalog CLI, a C++ runtime and a Firestone adapter are implemented with tests; "
                "the adapter commits a change only after re-verification."
            ),
            "evidence": ["blackstone/README.md", "blackstone/docs/kernels.md", "blackstone/tests/"],
            "gaps": ["The host must supply every required analysis and match the declared IR exactly"],
        },
        "features": [
            "191 executable Lua kernels with stable catalog identifiers",
            "Declared requires/preserves metadata and strict validation of kernel definitions",
            "Atomic directory loading with isolated global environments per kernel",
            "blackstone-kernels CLI filtered by IR or phase",
            "C++ runtime with kernel discovery and invalidation reporting",
            "Firestone adapter that verifies SSA before and after a rewrite",
        ],
        "usages": [
            {
                "name": "Inspect a catalog",
                "description": "Validate and list kernels with their requirements and contracts.",
                "example": "build-blackstone/blackstone-kernels blackstone/kernels --ir ssa",
            },
            {
                "name": "Run a kernel from C++",
                "description": "Execute a named kernel against a verified Firestone SSA graph.",
                "example": 'auto result = runtime.run("strength_reduction", graph, blackstone::IntegerSemantics::Modular);\n// result.changed, result.invalidated',
            },
        ],
        "depends_on": ["firestone"],
        "consumed_by": ["flintstone", "cornerstone/Cephyr", "cornerstone/Dynamo"],
        "docs": ["blackstone/README.md", "blackstone/docs/kernels.md", "blackstone/firestone-interop/"],
        "components": ["kernels", "lrewrite", "lua", "firestone-interop", "tools"],
    },
    {
        "id": "novostone",
        "path": "novostone/",
        "creed": "semantics-preserving-transformation",
        "summary": (
            "Executable compiler-method libraries: Datalog and CCDB foundations, database/query/ "
            "speculative IRs, verified rewrites, cost models, proof-carrying optimisation and the "
            "ActionSemantics language synthesizer. No external database, solver or ML runtime is "
            "needed for the core libraries."
        ),
        "entrypoint": "novostone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "Eight components with a CLI, examples, tests and STATUS documentation are "
                "implemented; PCC obligations are emitted with an Unknown discharge status when "
                "the optional Satie frontend is not compiled."
            ),
            "evidence": ["novostone/README.md", "novostone/STATUS.md", "novostone/PCC/README.md"],
            "gaps": ["PCC proof discharge depends on the optional Satie frontend"],
        },
        "features": [
            "Datalog: typed relations, indexed delta joins, semi-naive recursive fixed points",
            "CCDB: stable IDs, immutable snapshots, serialisable transactions, audit log",
            "DatabaseBasedIR, QueryBasedIR and SpeculativeIR with deoptimisation",
            "CostCC: ridge regression, calibration, drift quarantine and ranking",
            "PCC: deterministic rewrite artifacts, SMT-LIB2 obligations, independent replay",
            "ActionSemantics: .acsem parser and five synthesis targets",
        ],
        "usages": [
            {
                "name": "Run an IR program",
                "description": "Execute a sample loop program through the novostone CLI.",
                "example": "build-novostone/novostone run novostone/examples/sum-loop.nir 10",
            },
            {
                "name": "Emit a proof-carrying artifact",
                "description": "Build SMT-LIB2 obligations for a bounded rewrite prefix.",
                "example": "build-novostone/novostone pcc novostone/examples/pcc.nir --frontend smtlib2 --transforms constant_folding,local_cse",
            },
            {
                "name": "Synthesise an interpreter",
                "description": "Generate a C interpreter from Action Semantics equations.",
                "example": "build-novostone/ActionSemantics/acsem --target c novostone/ActionSemantics/examples/expressions.acsem -o expressions.c",
            },
        ],
        "depends_on": ["cornerstone/Aurocks", "cornerstone/ASDL"],
        "consumed_by": ["flintstone", "cornerstone/Dynamo", "moonstone/mahak"],
        "docs": ["novostone/README.md", "novostone/STATUS.md", "novostone/PCC/README.md"],
        "components": ["Datalog", "CCDB", "DatabaseBasedIR", "QueryBasedIR", "SpeculativeIR", "CostCC", "PCC", "ActionSemantics"],
    },
]
