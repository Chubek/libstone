#ifndef DYNAMO_REGISTER_VM_LIFT_HPP
#define DYNAMO_REGISTER_VM_LIFT_HPP

#include <dynamo/register_vm.hpp>
#include <dynamo/ssa.hpp>

namespace dynamo {

enum class RegisterVmLiftStatus { invalid, refused, lifted };

struct RegisterVmLiftResult {
    RegisterVmLiftStatus status = RegisterVmLiftStatus::refused;
    std::optional<SsaProgram> program;
    std::vector<VmProgramDiagnostic> diagnostics;
    std::vector<SsaDiagnostic> ssa_diagnostics;
    std::optional<std::int64_t> checked_return;
};

// First check the source using its register model. Lift reachable CFGs and
// private fixed cells to the supplied graphical model, with no parameters and
// live value phis (including loop-carried phis). Refuse calls, inconsistent value
// kinds, SSA resource limits and cycles that do not return within the budget.
// Success requires verify_ssa_program and matching concrete i64 returns from
// the checked VM and SSA evaluator at the single empty input. This is not an
// SMT equivalence proof; see docs/11-binary-lifting.md for the precise scope.
[[nodiscard]] RegisterVmLiftResult lift_register_vm_program(
    const Model &register_model, const RegisterVmProgram &program, const Model &ssa_model);

} // namespace dynamo

#endif
