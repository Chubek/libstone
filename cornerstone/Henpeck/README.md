# Henpecked — proof assistant implementation workbook

**Target:** `cornerstone/Henpecked` in Chubek/libstone  
**Edition:** 0.1, 2026-12-23  
**Status:** design, exercises, implementation contracts and executable miniature; not a production proof assistant.

Henpecked is a generic logical framework and proof assistant for mathematics, language semantics, compiler transformations, hardware and systems. It follows an LCF-style theorem boundary, starting with simply typed higher-order logic (HOL); a separately versioned dependent type theory (DTT) kernel is a later milestone. It borrows ideas, not source code, from Isabelle, Rocq and other interactive provers.

## Read in order

| Chapter | Outcome |
|---|---|
| [01](workbook/01-architecture.md) | Establish boundaries and ownership |
| [02](workbook/02-kernel.md) | Implement a small, auditable kernel |
| [03](workbook/03-terms.md) | Represent binders, types, conversion and substitution |
| [04](workbook/04-logics.md) | Build sound logical dialects |
| [05](workbook/05-language.md) | Build a parser, elaborator and language |
| [06](workbook/06-ir.md) | Lower proofs to a reproducible kernel IR |
| [07](workbook/07-tactics.md) | Construct proofs using tactics and automation |
| [08](workbook/08-certificates.md) | Integrate SAT, SMT and equality saturation safely |
| [09](workbook/09-dtt.md) | Plan the dependent type theory backend |
| [10](workbook/10-verification.md) | Verify compilers, programs and architectures |
| [11](workbook/11-synthesis.md) | Produce proof-carrying synthesized programs |
| [12](workbook/12-integration.md) | Map Libstone integrations and contracts |
| [13](workbook/13-tooling.md) | Build theory packaging, IDE and CLI |
| [14](workbook/14-testing.md) | Establish positive and adversarial verification |
| [15](workbook/15-roadmap.md) | Execute staged milestones and exercises |

Supplemental:
- `AGENTS.md`: contributor instructions and strict acceptance gates.
- `examples/`: proposed Henpecked source, SMT obligations and CCAMR extension sketches. Only files specifically marked executable can be run today.
- `reference/`: executable Python 3 miniature of the implicational natural-deduction kernel, illustrating checked proof terms and discharge.
- `tests/`: tests for the miniature plus production acceptance matrix.
- `templates/`: proposed manifest additions, package metadata and certificate fixture.
- `diagrams/`: architecture diagrams in Mermaid source.
- `SOURCES.md`: references and repository evidence.

Run the included miniature from this directory:

```sh
python3 reference/mini_kernel.py
python3 -m unittest discover -s tests -p 'test_*.py' -v
```

All language syntax, API names, file formats and integration points are proposed unless labeled as a current Libstone file or the tested miniature. No repository changes outside the workbook are included. Keep this archive as a design artifact, not a built proof assistant.
