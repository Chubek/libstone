#pragma once

#include "sequentir/ir.hpp"
#include <map>
#include <string>

namespace sequentir {
namespace worker2 {

// Check the source-cut indexing of selection and simulate the standard local
// slots. Only compare instruction strings when checking default selection.
inline void verify_allocated_schedule(const Program& p, const Schedule& schedule,
                                      const Target* default_target = nullptr) {
    verify_schedule(p, schedule);
    for (const auto& function : p.functions) {
        for (const auto& join : function.joins) {
            const auto& scheduled = schedule.at(function.name).at(join.name);
            const auto fail = [&](const std::string& message) {
                throw Error("allocated schedule " + function.name + "/" +
                            join.name + ": " + message);
            };
            if (scheduled.selected.size() != join.cuts.size())
                fail("incorrect selection size");
            if (default_target)
                for (std::size_t i = 0; i < join.cuts.size(); ++i)
                    if (scheduled.selected[i] != default_target->select(join.cuts[i]))
                        fail("incorrect selection for cut " + std::to_string(i));

            auto slot = [&](const std::string& name) -> std::size_t {
                auto it = scheduled.slots.find(name);
                if (it == scheduled.slots.end())
                    fail("missing slot for " + name);
                if (it->second >= scheduled.slot_count)
                    fail("slot out of range for " + name);
                return it->second;
            };
            // Sparse map avoids allocating memory proportional to untrusted
            // slot_count. Entries represent the last value written to a slot.
            std::map<std::size_t, std::string> contents;
            for (const auto& parameter : join.params) {
                auto id = slot(parameter.name);
                if (!contents.emplace(id, parameter.name).second)
                    fail("incoming parameters share a slot");
            }
            auto read = [&](const Operand& operand) {
                if (operand.literal()) return;
                auto id = slot(operand.text);
                auto it = contents.find(id);
                if (it == contents.end() || it->second != operand.text)
                    fail("value unavailable for " + operand.text);
            };
            for (auto index : scheduled.order) {
                const auto& cut = join.cuts[index];
                for (const auto& operand : cut.args) read(operand);
                contents[slot(cut.into.name)] = cut.into.name;
            }
            const auto& exit = join.exit;
            if (exit.kind != Transfer::Kind::jump) read(exit.value);
            if (exit.kind != Transfer::Kind::ret)
                for (const auto& operand : exit.yes.args) read(operand);
            if (exit.kind == Transfer::Kind::branch)
                for (const auto& operand : exit.no.args) read(operand);
        }
    }
}

inline void verify_allocated_schedule(const Program& p, const Target& target,
                                      const Schedule& schedule) {
    verify_allocated_schedule(p, schedule, &target);
}

} // namespace worker2
} // namespace sequentir
