Below is a **comprehensive, categorized catalogue of model / specification languages** that are used to describe **systems, domains, architectures, semantics, behavior, data, computation, and transformations**.

Given your background (compiler pipelines, IRs, formal specs), this list is intentionally **broad but precise**, and separates **architectural**, **formal**, **executable**, and **analysis-oriented** specification languages.

---

## 1. General-Purpose Modeling Languages (GPML)

### UML Family (OMG)
- **UML (Unified Modeling Language)**
  - Class diagrams
  - Component diagrams
  - Sequence diagrams
  - State machines
  - Activity diagrams
- **SysML** (Systems engineering extension of UML)
- **MARTE** (Modeling and Analysis of Real-Time and Embedded systems)

Strength: industry standard, tooling  
Weakness: informal semantics unless constrained

---

## 2. Architecture Description Languages (ADLs)

Specifically for **components, connectors, and dependencies** (closest to your “domains” DSL).

### Classical ADLs
- **Acme**
- **Wright**
- **Rapide**
- **MetaH**
- **AADL** (Architecture Analysis & Design Language)
- **C2 ADL**
- **Darwin**

### Modern / Practical
- **Archimate**
- **AADL Annexes** (Behavior, Error Model)
- **xADL**
- **OASIS TOSCA** (cloud/service architecture)

---

## 3. Model-Driven Engineering (MDE / MDD)

### Meta-modeling Languages
- **MOF (Meta-Object Facility)**
- **Ecore (EMF)**
- **KM3**
- **MetaEdit+**

### Transformation Languages
- **ATL** (Atlas Transformation Language)
- **QVT** (Relations / Operational)
- **ETL** (Epsilon Transformation Language)
- **VIATRA**

---

## 4. Formal Specification Languages (Mathematical Semantics)

### Set / Logic-Based
- **Z**
- **Object-Z**
- **B-Method**
- **Event-B**
- **VDM / VDM-SL / VDM++**
- **Alloy**
- **TLA+**

### Process Algebras
- **CSP**
- **π-calculus**
- **CCS**
- **ACP**
- **LOTOS**

### State / Transition-Oriented
- **Temporal Logic (LTL, CTL, CTL\*)**
- **Statecharts**
- **I/O Automata**

---

## 5. Behavioral & Executable Specification Languages

### Guarded / Reactive
- **SMV / NuSMV**
- **Promela (SPIN)**
- **UPPAAL**
- **PRISM**
- **Murϕ**

### Functional / Semantic
- **K Framework**
- **Ott**
- **Redex**
- **Maude**
- **ASF+SDF**

These are heavily used for **language semantics (PL research)**.

---

## 6. Domain-Specific Modeling Languages (DSL Meta-languages)

### DSL Definition Frameworks
- **Xtext**
- **JetBrains MPS**
- **Spoofax**
- **TextX**
- **ANTLR + semantic DSL layers**
- **Rascal**

### Grammar-Oriented
- **EBNF**
- **ABNF**
- **PEG**
- **SDF**

---

## 7. Software Component & Service Specification

### Interface / Contract
- **IDL (CORBA IDL)**
- **Protocol Buffers**
- **Thrift**
- **Avro**
- **OpenAPI / Swagger**
- **GraphQL SDL**

### Behavioral Protocols
- **Session Types**
- **Behavioral Types**
- **Typestate Languages**

---

## 8. Data Modeling & Schema Languages

- **Entity–Relationship (ER)**
- **ORM**
- **SQL DDL**
- **JSON Schema**
- **YAML Schema**
- **XML Schema (XSD)**
- **RELAX NG**
- **ShEx** / **SHACL**

---

## 9. Hardware & Low-Level System Specification

### Hardware Description
- **VHDL**
- **Verilog / SystemVerilog**
- **Chisel**
- **Bluespec**
- **SystemC**

### Instruction-Set / VM Specs
- **Sail**
- **nML**
- **LISA**
- **ISLE**

---

## 10. Configuration & Deployment Models

- **Nix**
- **Terraform**
- **Ansible**
- **Helm Charts**
- **Docker Compose**
- **Kubernetes YAML**

These are *executable specifications* of systems.

---

## 11. Verification-Oriented Specification

- **Boogie**
- **WhyML**
- **Spec#**
- **JML**
- **ACSL**
- **SPARK**

---

## 12. Compiler- & Language-Oriented Specifications (Your Area)

### Semantics & IR
- **LLVM IR**
- **MLIR**
- **CIL**
- **RTL (GCC)**
- **SSA (formalized variants)**
- **K-normal forms**
- **ANF**

### Rewriting / Lowering
- **Rewrite rules (term rewriting systems)**
- **Stratego**
- **MLIR dialect specifications**

---

## 13. Knowledge & Ontology Specification

- **OWL**
- **RDF Schema**
- **Description Logics**
- **Common Logic**

---

## 14. Mathematical / Category-Theoretic Models

- **Algebraic Specification Languages**
  - CASL
  - OBJ
- **Coq**
- **Agda**
- **Isabelle/HOL**
- **Lean**

---

## 15. Visual & Hybrid Specification

- **Petri Nets**
- **Colored Petri Nets**
- **BPMN**
- **DMN**

---

## 16. Custom / Research DSLs (Common Pattern Families)

Not standardized but widely seen:
- Pipeline DSLs (compiler passes)
- Dependency graphs DSLs
- Dataflow graph DSLs
- Control-flow DSLs
- IR description DSLs
- Typestate DSLs

---

## Big-Picture Taxonomy (One-Liner)

> **All model specification languages fall into one or more of:**
- Structural (what exists)
- Behavioral (what happens)
- Architectural (how parts connect)
- Semantic (what it means)
- Transformational (how it evolves)
- Analytical (what properties hold)

---

### If you want next steps
I can:
- Narrow this down to **languages suitable for defining “domains” like compiler passes**
- Propose a **meta-model** that unifies ADL + formal semantics
- Compare **K vs TLA+ vs Alloy** for compiler & IR specification
- Help place your DSL precisely within this taxonomy (and justify its novelty)

Just say which direction you want to go.