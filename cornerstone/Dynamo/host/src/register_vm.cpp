#include <dynamo/ldynamo.hpp>
#include <dynamo/register_vm.hpp>

#include "ccamr_ingest.hpp"
#include "model_fields.hpp"

#include <algorithm>
#include <utility>

namespace dynamo::model_detail {

RegisterVmProfile parse_register_vm(const Project &project, const ParsedCcamr &parsed) {
    const Location loc{project.control.path};
    const Record control(loc, parsed.profile, "control profile");
    control.allow({"name", "kind", "register", "registers", "state", "operations", "lifting", "semantics"});

    RegisterVmProfile profile;
    profile.register_type = type_name(loc, control.require("register"), "register");
    const auto &count = loc.expect(control.require("registers"), CcamrKind::integer, "registers");
    if (count.integer <= 0)
        loc.error(count.span, "'registers' must be positive");
    if (!std::in_range<std::size_t>(count.integer))
        loc.error(count.span, "'registers' exceeds the supported register count");
    profile.register_count = static_cast<std::size_t>(count.integer);

    const Record state(loc, control.require("state"), "state");
    state.allow({"registers", "memory", "pc"});
    for (const auto key : {"registers", "memory", "pc"})
        state.require(key);
    for (const auto &field : state.value.fields)
        profile.state.emplace_back(field.name, loc.text(field.value, field.name));

    profile.operations = strings(loc, control.require("operations"), "operations");
    if (const auto *value = control.find("semantics")) {
        const Record semantics(loc, *value, "semantics");
        for (const auto &field : semantics.value.fields) {
            if (std::ranges::find(profile.operations, field.name) == profile.operations.end())
                loc.error(field.span, "semantics for undeclared operation '" + field.name + "'");
            profile.semantics.emplace_back(field.name, loc.text(field.value, field.name));
        }
    }

    const Record lifting(loc, control.require("lifting"), "lifting");
    lifting.allow({"register_state", "memory_state", "normalise", "recover"});
    profile.register_state = lifting.text("register_state");
    profile.memory_state = lifting.text("memory_state");
    profile.normalise = strings(loc, lifting.require("normalise"), "normalise");
    profile.recover = strings(loc, lifting.require("recover"), "recover");
    return profile;
}

} // namespace dynamo::model_detail
