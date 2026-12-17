#include "cli/commands/build.hpp"
#include "image/builder.hpp"
#include "util/logging.hpp"

namespace dompod {
namespace cli {
namespace commands {

int build(const BuildOptions &options) {
    auto logger = util::get_logger("build");
    logger->info("build command invoked for {}", options.context_dir);

    image::BuildContext ctx;
    ctx.context_dir = options.context_dir;
    ctx.podfile_path = options.podfile_path;
    ctx.output_tag = options.output_tag;
    ctx.no_cache = options.no_cache;
    ctx.squash = options.squash;

    return image::Builder(ctx).build();
}

} // namespace commands
} // namespace cli
} // namespace dompod
