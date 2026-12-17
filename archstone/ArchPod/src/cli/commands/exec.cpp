#include "cli/app.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int exec(const std::vector<std::string> &args) {
    auto logger = util::get_logger("exec");
    logger->info("exec command invoked");
    return 0;
}

} // namespace commands
} // namespace cli
} // namespace dompod
