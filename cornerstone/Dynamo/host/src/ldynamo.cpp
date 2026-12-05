#include "model.hpp"
#include "emit_c11.hpp"

#include <algorithm>
#include <utility>

namespace dynamo {

Model::Model(std::shared_ptr<const IrModel> ir) noexcept : ir_(std::move(ir)) {}

const std::string &Model::name() const noexcept { return ir_->name; }
const std::string &Model::kind() const noexcept { return ir_->kind; }
const std::vector<Operation> &Model::operations() const noexcept { return ir_->operations; }
std::size_t Model::operation_count() const noexcept { return ir_->operations.size(); }
const GraphicalProfile *Model::graphical_profile() const noexcept {
    return ir_->graphical ? &*ir_->graphical : nullptr;
}
const TreeProfile *Model::tree_profile() const noexcept {
    return ir_->tree ? &*ir_->tree : nullptr;
}
const StackVmProfile *Model::stack_vm_profile() const noexcept {
    return ir_->stack_vm ? &*ir_->stack_vm : nullptr;
}
const RegisterVmProfile *Model::register_vm_profile() const noexcept {
    return ir_->register_vm ? &*ir_->register_vm : nullptr;
}
const std::string &Model::control_ast() const noexcept { return ir_->serialized_ast; }
const std::vector<ProfileDirective> &Model::control_directives() const noexcept { return ir_->directives; }
const std::vector<FacetDescriptor> &Model::facets() const noexcept { return ir_->facets; }

const FacetDescriptor *Model::find_facet(std::string_view kind,
                                         std::string_view name) const noexcept {
    const auto &profiles = ir_->facets;
    const auto match = std::find_if(profiles.begin(), profiles.end(), [&](const auto &profile) {
        return profile.kind == kind && profile.name == name;
    });
    return match == profiles.end() ? nullptr : &*match;
}

Model build(const Project &project) {
    return Model(std::make_shared<IrModel>(normalize(project)));
}

std::string emit_c11(const Model &model) { return emit_c11(*model.ir_); }

} // namespace dynamo
