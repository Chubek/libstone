#include <dynamo/ldynamo.hpp>
#include <dynamo/stack_vm.hpp>

#include "ccamr_ingest.hpp"
#include "model_fields.hpp"

#include <set>
#include <utility>

namespace dynamo::model_detail {
namespace {

std::size_t effect_count(const Record &effect, std::string_view name) {
    const auto &value = effect.require(name);
    const auto count = effect.loc.expect(value, CcamrKind::integer, name).integer;
    if (!std::in_range<std::size_t>(count))
        effect.loc.error(value.span, "'" + std::string(name) + "' must be a nonnegative integer representable as size_t");
    return static_cast<std::size_t>(count);
}

} // namespace

StackVmProfile parse_stack_vm(const Project &project, const ParsedCcamr &parsed) {
    const Location loc{project.control.path};
    const Record control(loc, parsed.profile, "control profile");
    control.allow({"name", "kind", "value", "verification", "state", "instructions"});

    StackVmProfile profile;
    profile.value_type = type_name(loc, control.require("value"), "value");
    profile.verification = control.text("verification");

    const Record state(loc, control.require("state"), "state");
    state.allow({"operand_stack", "call_stack", "ip", "memory"});
    for (const auto name : {"operand_stack", "call_stack", "ip", "memory"})
        state.require(name);
    for (const auto &field : state.value.fields)
        profile.state.emplace_back(field.name, loc.text(field.value, field.name));

    const auto &instructions = control.require("instructions");
    std::set<std::string> names;
    for (const auto &entry : array(loc, instructions, "instructions")) {
        const Record fields(loc, entry.value, "instruction");
        fields.allow({"name", "encoding", "effect", "semantics"});
        StackVmInstruction instruction;
        instruction.name = fields.text("name");
        if (!names.insert(instruction.name).second)
            loc.error(fields.require("name").span, "duplicate instruction '" + instruction.name + "'");

        const auto &encoding = fields.require("encoding");
        for (const auto &part : array(loc, encoding, "encoding")) {
            const auto &value = part.value;
            if (value.kind == CcamrKind::integer) {
                if (!std::in_range<std::uint8_t>(value.integer))
                    loc.error(value.span, "encoding byte must be in [0, 255]");
                instruction.encoding.emplace_back(static_cast<std::uint8_t>(value.integer));
            } else {
                instruction.encoding.emplace_back(loc.text(value, "encoding entry"));
            }
        }
        if (instruction.encoding.empty())
            loc.error(encoding.span, "'encoding' must not be empty");

        const Record effect(loc, fields.require("effect"), "effect");
        effect.allow({"pop", "push"});
        instruction.pop = effect_count(effect, "pop");
        instruction.push = effect_count(effect, "push");
        instruction.semantics = fields.optional_text("semantics");
        profile.instructions.push_back(std::move(instruction));
    }
    if (profile.instructions.empty())
        loc.error(instructions.span, "'instructions' must declare at least one instruction");
    return profile;
}

} // namespace dynamo::model_detail
