# Architecture kernel layers

The architecture kernels are grouped by responsibility: `abi` assigns calling
convention locations, `encoding` handles instruction bytes, `binformat` handles
object format details, `compute` handles GPU execution models, and `extension`
contains target features such as RVV and SVE. Shared target facts live in
`_arch_specs.py`; binary format facts live in `_binformat_facts.py`.

Use `kernel_layers()` from `domainlet.bekern.arch.coverage` to inspect the
shipped modules in each layer. `missing_layers("riscv32")` reports missing
base families. The inventory reports module presence only: it does not certify
instruction coverage, ABI completeness, or availability of optional native
toolchains. SLEIGH processor discovery is exposed separately by the arch
package and may enumerate targets without dedicated Bekern kernels.

RISC-V LP64D and ILP32D describe floating point saved registers separately
from integer saved registers. Their `fpr_callee_saved` field contains `f8`,
`f9`, and `f18` through `f27`, following the hard float calling convention.
