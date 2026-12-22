#pragma once

#include <quoinstone/document.hpp>
#include "../templating/qmr_template.h"

#include <string>
#include <utility>

namespace quoinstone::integrations {

// Explicit opt-in: the complete document source is a trusted QMR template.
// Context and options are captured by value for the compiler's lifetime.
inline void enable_qmr_document(document::Compiler& compiler,
                                moonstone::qmr::Context context = {},
                                moonstone::qmr::Options options = {},
                                std::string name = "<document-template>") {
    quointex::templating::QmrTemplate renderer(std::move(options));
    compiler.add_transform(
        [renderer = std::move(renderer), context = std::move(context),
         name = std::move(name)](std::string_view source) {
            return renderer.render(source, context, name);
        });
}

} // namespace quoinstone::integrations
