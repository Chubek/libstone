#include "cli/app.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int run(const std::vector<std::string> &args) {
    auto logger = util::get_logger("run");
    logger->info("run command invoked");
    return 0;
}

} // namespace commands
} // namespace cli
} // namespace dompod
