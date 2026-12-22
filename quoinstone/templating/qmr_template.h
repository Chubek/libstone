#pragma once

#include <qmr/Qmr.hpp>

#include <filesystem>
#include <string>
#include <string_view>

namespace quointex::templating {

// An opt-in preprocessing step. QMR errors propagate to the caller; no TeX
// compilation is attempted here. Interpolated values are not TeX-escaped.
class QmrTemplate {
public:
    explicit QmrTemplate(moonstone::qmr::Options options = {});

    std::string render(std::string_view source,
                       const moonstone::qmr::Context& context = {},
                       std::string name = "<template>") const;
    std::string render_file(const std::filesystem::path& path,
                            const moonstone::qmr::Context& context = {},
                            const std::filesystem::path& root = {}) const;

private:
    moonstone::qmr::Engine engine_;
};

} // namespace quointex::templating
