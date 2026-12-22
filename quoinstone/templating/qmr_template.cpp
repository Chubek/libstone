#include "qmr_template.h"

#include <utility>

namespace quointex::templating {
namespace {
moonstone::qmr::Options tex_options(moonstone::qmr::Options options) {
    // QMR has no TeX codec. HTML escaping corrupts TeX source.
    options.codec = moonstone::qmr::Codec::Plain;
    return options;
}
} // namespace

QmrTemplate::QmrTemplate(moonstone::qmr::Options options)
    : engine_(tex_options(std::move(options))) {}

std::string QmrTemplate::render(std::string_view source,
                                const moonstone::qmr::Context& context,
                                std::string name) const {
    return engine_.render(source, context, std::move(name));
}

std::string QmrTemplate::render_file(const std::filesystem::path& path,
                                     const moonstone::qmr::Context& context,
                                     const std::filesystem::path& root) const {
    return engine_.render_file(path, context, root);
}
} // namespace quointex::templating
