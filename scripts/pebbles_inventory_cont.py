"""Continuation of the curated top-level Pebble inventory.

`pebbles_worker.py` concatenates PEBBLES and PEBBLES_CONT. The split exists only
to keep each source file small enough to review comfortably.
"""

PEBBLES_CONT = [
    {
        "id": "wetstone",
        "path": "wetstone/",
        "creed": "conservative-reasoning",
        "summary": (
            "A C++20 static-analysis layer: abstract interpretation domains and fixpoint solvers, "
            "dataflow, path/CFG analysis, pointer and alias analysis, symbolic execution, "
            "interprocedural summaries, verification, repair suggestions and an optional "
            "equality-saturation adapter."
        ),
        "entrypoint": "wetstone/Wetstone.hpp",
        "completion": {
            "level": "functional",
            "assessment": (
                "The originally empty headers now have working implementations, additional "
                "domains, examples and a documented soundness contract; optional Satie, "
                "Equinox-NG and Flintstone adapters are gated by explicit CMake options."
            ),
            "evidence": ["wetstone/README.md", "wetstone/BUILD_REPORT.md", "wetstone/examples/"],
            "gaps": ["No general convex-polyhedra engine is claimed", "Repair suggestions are heuristics, not verified patches"],
        },
        "features": [
            "Interval, constant, sign, parity, congruence, known-bits and reduced-product domains",
            "Generic worklist solvers, SCCP, liveness, value numbering and slicing",
            "Dominance, natural loops, SCCs, bounded path enumeration and taint tracking",
            "Andersen points-to, alias classification, escape detection and effect summaries",
            "Typed symbolic expressions, SMT-LIB2 generation, Boolean and bounded LIA solving",
            "SARIF diagnostics, repair candidates and interprocedural caching",
            "Explicit soundness and scope contracts with converged/truncated flags",
        ],
        "usages": [
            {
                "name": "Run an interval analysis",
                "description": "Build a small function, validate it and analyse intervals.",
                "example": 'ir::Function f; /* blocks ... */ f.validate();\nauto result = ai::analyze_intervals(f);\nif (!result.converged) { /* budget exhausted */ }',
            },
            {
                "name": "Build and test",
                "description": "Configure the header-only component and run its CTest suite.",
                "example": "cmake -S wetstone -B build-wetstone -DCMAKE_BUILD_TYPE=Release && cmake --build build-wetstone --parallel && ctest --test-dir build-wetstone --output-on-failure",
            },
        ],
        "depends_on": ["firestone", "flintstone"],
        "consumed_by": ["cornerstone/Dynamo", "novostone"],
        "docs": ["wetstone/README.md", "wetstone/INSTALL.md", "wetstone/docs/"],
        "components": ["abstract-interp", "dataflow-analysis", "path-analysis", "pointer-analysis", "alias-analysis", "symbolic-exec", "interprocedural", "verification", "repair-suggest", "models"],
    },
    {
        "id": "weighstone",
        "path": "weighstone/",
        "creed": "conservative-reasoning",
        "summary": (
            "CCINT, a C++20 header-only toolkit of exact integer arithmetic and conservative "
            "reasoning primitives for optimizers: bit vectors, intervals, congruences, polyhedra, "
            "affine dependence analysis, loop and tensor reasoning, and deterministic graphs."
        ),
        "entrypoint": "weighstone/include/Weighstone/CCINT.hpp",
        "completion": {
            "level": "functional",
            "assessment": (
                "All components are inline header definitions with tests, examples, a manual and "
                "a file-by-file MANIFEST.yaml; verdicts and budgets are explicit, and "
                "GMP/ISL/Z3/LLVM are deliberately not integrated."
            ),
            "evidence": ["weighstone/README.md", "weighstone/MANIFEST.yaml", "weighstone/examples/"],
            "gaps": ["No projection or parametric scheduler", "Mixed domains may return unknown"],
        },
        "features": [
            "Exact BigInt arithmetic, Euclidean division, GCD, CRT and rationals",
            "Arbitrary-width BitVector with checked arithmetic and known-bits facts",
            "Intervals, congruences, reduced products and linear-expression range proofs",
            "Bareiss determinant, affine recurrences and a small symbolic rewrite engine",
            "Integer polyhedra, affine maps and budgeted emptiness/universal proofs",
            "Bounded affine memory-dependence analysis and loop interchange legality",
            "Tensor shapes, broadcasting, strided layouts and index-bounds proofs",
        ],
        "usages": [
            {
                "name": "Check overflow explicitly",
                "description": "Use checked addition on a fixed-width bit vector.",
                "example": 'BitVector x(8, 255);\nauto sum = checked_add(x, BitVector(8, 1));\nreturn (sum.unsigned_overflow && sum.value.unsigned_value() == 0) ? 0 : 1;',
            },
            {
                "name": "Prove an interchange legal",
                "description": "Combine loop-domain, access-map, layout and dependence facts.",
                "example": 'auto safe = prove_in_bounds(domain, access, layout.shape());\nauto deps = analyze_dependences(domain, {{"A", layout.linearize(access), true}});',
            },
        ],
        "depends_on": ["third_party/boost"],
        "consumed_by": ["cornerstone/Dynamo", "wetstone", "flintstone"],
        "docs": ["weighstone/README.md", "weighstone/manual/", "weighstone/MANIFEST.yaml"],
        "components": ["include/Weighstone/CCINT", "support", "examples", "tests"],
    },
    {
        "id": "moonstone",
        "path": "moonstone/",
        "creed": "executable-semantics",
        "summary": (
            "C++20 language-runtime and program-safety toolkits: Chisel ownership analysis, Syren "
            "diagnostics, Supersonic bounded synthesis, ExoML contract extraction and static FFI, "
            "Prolific profiling, Plaid continuations and structured concurrency, QMR, Exotract, "
            "Mahak benchmarking and the language-safety core."
        ),
        "entrypoint": "moonstone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "A working, tested implementation baseline with 36 CTest tests when tools and "
                "optional checks are available; the README explicitly states it is not a "
                "production concurrency runtime, borrow checker, vectorizer or compiler pipeline."
            ),
            "evidence": ["moonstone/README.md", "moonstone/docs/STATUS.md", "moonstone/mahak/DESIGN.md"],
            "gaps": ["Several subsystems document explicit non-goals", "CI across architectures is a separate gate"],
        },
        "features": [
            "Chisel CFG ownership analysis, explicit loans/regions and a demonstration rooted GC",
            "Syren S-expression diagnostic rules, stderr/SARIF and repair callbacks",
            "Supersonic bounded integer-expression synthesis with a CEGIS callback",
            "ExoML generated DSL frontend, typed auto-binding, StaticFFI and C11 discovery",
            "Prolific event profiling, LMDB cache, JSON reports and Lua replay/advice",
            "Plaid CPS machine, effect handlers, work-stealing pool, channels and actors",
            "Mahak benchmark engine with profiles, statistics, comparisons and Graphviz trends",
        ],
        "usages": [
            {
                "name": "Use structured concurrency",
                "description": "Submit work to a pool and exchange a value over a channel.",
                "example": 'loom::WorkStealingPool workers(4);\nconduit::Channel<int> messages(8);\nworkers.submit([&]{ messages.send(42); }).get();\nint answer = *messages.receive();',
            },
            {
                "name": "Validate a benchmark suite",
                "description": "Check a strict Mahak manifest before planning or running it.",
                "example": "mahak validate moonstone/mahak/suites/cephyr-optimization.json\nmahak validate moonstone/mahak/suites/dynamo-ir.json",
            },
        ],
        "depends_on": ["third_party/"],
        "consumed_by": ["flintstone", "cornerstone/Dynamo", "cornerstone/Cephyr"],
        "docs": ["moonstone/README.md", "moonstone/docs/STATUS.md", "moonstone/mahak/DESIGN.md"],
        "components": ["core", "chisel", "syren", "supersonic", "exoml", "exotract", "prolific", "plaid", "qmr", "mahak", "nerotypical", "integrations"],
    },
    {
        "id": "sandstone",
        "path": "sandstone/",
        "creed": "bytes-are-the-contract",
        "summary": (
            "A retargetable assembler framework and architecture-tooling suite: SandAS with "
            "DSymspec profiles and SymAS databanks, a spec compiler, ArchML architecture "
            "compilation, SandSLAB code generation, decoders, bindings and ISA descriptions."
        ),
        "entrypoint": "sandstone/README.md",
        "completion": {
            "level": "functional",
            "assessment": (
                "The assembler, SymAS reader/encoder/builder, DSymspec compiler, ArchML compiler "
                "(17 profiles), SWIG bindings and end-to-end pipeline tests are implemented; "
                "assembler/linker validation documents the remaining limits."
            ),
            "evidence": ["sandstone/README.md", "sandstone/SYMAS.md", "sandstone/docs/assembler-linker-validation.md"],
            "gaps": ["Instruction-field relocation support is documented as limited on some architectures"],
        },
        "features": [
            "Normative SymAS format with .symas databanks (magic 0xCEEB09)",
            "DSymspec Lua profiles compiled into standalone C11 assembler includes",
            "ArchML .am/.aml validation and C++20 encoder/decoder generation",
            "sandstone-as CLI with target, syntax and custom-bank selection",
            "SandSLAB machine-near IR with assembly/binary emission and branch fixups",
            "ArchML inline Lua, source macros and a C/C++ extension SDK",
            "SWIG 4.0 bindings and Python ISA goldens",
        ],
        "usages": [
            {
                "name": "Assemble for a target",
                "description": "Select a built-in DSymspec profile and produce a binary.",
                "example": "./build/assembler/sandstone-as --target riscv64 -o hello.bin hello.s",
            },
            {
                "name": "Generate an ArchML header",
                "description": "Emit standalone C++ encoders and decoders from a profile.",
                "example": "./build/archml/archml --target cpp -o riscv64.hpp archml/stdspec/riscv64.am",
            },
        ],
        "depends_on": ["third_party/"],
        "consumed_by": ["flintstone", "yellowstone", "cornerstone/Cephyr", "cornerstone/Dynamo"],
        "docs": ["sandstone/README.md", "sandstone/SYMAS.md", "sandstone/GUIDE.md"],
        "components": ["assembler", "decoder", "compiler", "dsymspec", "archml", "sandslab", "isa", "bindings"],
    },
    {
        "id": "tourchstone",
        "path": "tourchstone/",
        "creed": "stable-boundaries",
        "summary": (
            "Native interoperability: XBind binding specifications and generators, qBFD-backed "
            "dynamic loading, and libffi/dyncall-style dynamic invocation with ABI layouts over "
            "Sandstone ISA data."
        ),
        "entrypoint": "tourchstone/README.md",
        "completion": {
            "level": "partial",
            "assessment": (
                "XBind is the primary implemented surface with a spec runner, JSON IR, signature "
                "probes and a Lua emitter; dynload and dyninvoke are option-gated on the active "
                "qBFD component, and callbacks, records and automatic ownership marshalling are "
                "documented as unsupported."
            ),
            "evidence": ["tourchstone/README.md", "tourchstone/xbind/MANUAL.md", "tourchstone/REGIMEN.md"],
            "gaps": ["Only the Lua scalar/string/explicit-opaque emitter is implemented", "Native loader/invocation options are off unless qBFD is active"],
        },
        "features": [
            "Strict .xbind spec runner with JSON IR and compiler signature probes",
            "Nine-target inventory: D, Go, Java, Lua, NodeJS, OCaml, Python, Ruby, Rust",
            "Lua/DomLuaBind generator and self-binding specs",
            "qBFD-backed dynamic loader with object inspection",
            "ABI layout, call and closure support for ELF/Mach-O/PE",
            "Aggregate Tourchstone.xbind plus per-component specs",
        ],
        "usages": [
            {
                "name": "Check a binding spec",
                "description": "Validate a committed .xbind spec against its header.",
                "example": "/tmp/opencode/xbind-build/xbind --check-spec hello tourchstone/xbind/examples/hello",
            },
            {
                "name": "List binding targets",
                "description": "Inspect the configured target inventory.",
                "example": "/tmp/opencode/xbind-build/xbind --list-targets",
            },
        ],
        "depends_on": ["yellowstone", "sandstone"],
        "consumed_by": ["flintstone", "cornerstone/Dynamo"],
        "docs": ["tourchstone/README.md", "tourchstone/xbind/MANUAL.md", "tourchstone/xbind/INTEROPERABILITY.md"],
        "components": ["xbind", "dynload", "dyninvoke"],
    },
    {
        "id": "yellowstone",
        "path": "yellowstone/",
        "creed": "bytes-are-the-contract",
        "summary": (
            "Binary tooling: a format-neutral qBFD object reader, the qobjld linker with "
            "scriptable layout, and object utilities (dump, nm, strip, ar, copy, size, string), "
            "plus qDWARF, qWasm, quarantine and infobank ISA descriptions."
        ),
        "entrypoint": "yellowstone/manual/README.md",
        "completion": {
            "level": "partial",
            "assessment": (
                "qBFD, qobjld and the object utilities are implemented with a 26-chapter manual, "
                "linker-script SDK and validation reports; the aggregate build gates the full "
                "suite behind LIBSTONE_BUILD_YELLOWSTONE, and mixed-architecture and "
                "instruction-field relocation cases are diagnosed explicitly."
            ),
            "evidence": ["yellowstone/AGENTS.md", "yellowstone/manual/README.md", "yellowstone/ld/VALIDATION.md"],
            "gaps": ["Full suite is off by default in the aggregate build", "Unsupported instruction-field relocations are explicit errors"],
        },
        "features": [
            "qBFD: ELF/PE/Mach-O/WASM objects, sections, symbols, relocations, endianness",
            "qobjld: architecture-checked inputs, archives, static relocations, script SDK",
            "PE/COFF and Mach-O linker backend bridges",
            "qobjdump ISA-aware disassembly with --semantics and --register-names",
            "Object utilities: qobjnm, qobjstrip, qobjar, qobjcp, qobjsize, qobjstr",
            "qDWARF and qWasm inspection and an ISA infobank",
        ],
        "usages": [
            {
                "name": "Disassemble with ISA data",
                "description": "Use processor descriptions from the infobank.",
                "example": "qobjdump -d --isa-dir infobank/isa program.o",
            },
            {
                "name": "Build the object tools",
                "description": "Configure the component and build the utilities.",
                "example": "cmake -S yellowstone -B build-yellowstone && cmake --build build-yellowstone --parallel",
            },
        ],
        "depends_on": ["sandstone"],
        "consumed_by": ["tourchstone", "limestone", "cornerstone/Dynamo"],
        "docs": ["yellowstone/manual/README.md", "yellowstone/manual/11-tools.md", "yellowstone/AGENTS.md"],
        "components": ["qbfd", "ld", "dump", "nm", "strip", "ar", "copy", "size", "string", "qdwarf", "qwasm", "infobank"],
    },
]
