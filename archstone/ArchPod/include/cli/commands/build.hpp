#ifndef DOMPOD_CLI_COMMANDS_BUILD_HPP
#define DOMPOD_CLI_COMMANDS_BUILD_HPP

#include <string>

namespace dompod {
namespace cli {
namespace commands {

struct BuildOptions {
    std::string context_dir;
    std::string podfile_path;
    std::string output_tag;
    bool no_cache = false;
    bool squash = false;
};

int build(const BuildOptions &options);

} // namespace commands
} // namespace cli
} // namespace dompod

#endif
