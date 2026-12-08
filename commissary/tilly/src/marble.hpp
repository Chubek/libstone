#pragma once

#include <string>
#include <vector>

namespace tilly_marble {
struct Module {
    std::string name;
    std::string source;
};
struct Execution {
    std::string entrypoint;
    std::string source;
    std::vector<Module> modules;
};

using Execute = int (*)(int argc, char **argv, const Execution *snapshot);
int command(int argc, char **argv, Execute execute);
}
