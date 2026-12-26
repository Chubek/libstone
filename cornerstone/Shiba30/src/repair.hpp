#pragma once
#include "shiba30_repair.h"
#include <libdiag/RepairEngine.hpp>
#include <map>
struct ShibaRepairState {
    struct Provider { sh_repair_provider callback; void *user; };
    struct Validator { sh_repair_validator callback; void *user; };
    std::map<std::string,Provider> providers;
    std::map<std::string,Validator> validators;
    firestone::diag::RepairReport report;
    firestone::diag::SourceManager snapshot;
    std::string file, preview;
    uint64_t semanticRevision = 0;
    bool generating = false;
};
