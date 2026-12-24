#pragma once

#include "sequentir/ir.hpp"

namespace sequentir {
// An alternative local list scheduler. Among ready cuts, it prefers those
// that retire the most live operands, then the longest latency-weighted
// dependency path, then source order. The returned schedule contains only
// orders; run a backend's select and allocate passes before emission.
// This heuristic does not guarantee a minimum slot count.
Schedule schedule_low_pressure(const Program&, const Target&);

// Schedule the cuts in each join with Firestone's resource-aware list scheduler.
// The target supplies latency. The callback can assign a resource, occupancy
// in cycles and capacity units per cut; an empty callback uses one ALU unit.
struct ScheduleResource {
    std::string name = "alu";
    std::size_t occupancy = 1;
    std::size_t units = 1;
};
struct FirestoneScheduleOptions {
    std::size_t issue_width = 1;
    std::map<std::string, std::size_t> resources{{"alu", 1}};
    std::function<ScheduleResource(const Cut&)> resource;
};
Schedule schedule_firestone(const Program&, const Target&, const FirestoneScheduleOptions& = {});

// Select the initial scheduling pass. The backend's existing schedule hook,
// selection, allocation and emission still run in that order. A custom
// scheduler must return a valid order for every join; later passes own the
// selected instructions and slots.
struct PipelineOptions {
    std::function<Schedule(const Program&, const Target&)> scheduler;
};
std::string compile(const Program&, const Target&, const Backend&, const PipelineOptions&);
} // namespace sequentir
