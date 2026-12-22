#include "ezvizz.h"

#include "../extensions/extensions.h"
#include "../g3/g3.h"

namespace domtex {

bool ezvizz_render_events(const std::string& events,
                          const std::string& backend, std::string& rendered,
                          std::string& error) {
    const g3::RenderResult result = g3::render(events, backend);
    if (!result.ok) {
        error = result.error;
        return false;
    }
    rendered = result.output;
    return true;
}

EzvizzExtension::EzvizzExtension() = default;

const char* EzvizzExtension::name() const { return "ezvizz"; }

const char* EzvizzExtension::version() const { return "0.1.0"; }

void EzvizzExtension::initialize(Engine& engine) { (void)engine; }

void EzvizzExtension::shutdown() {}

void EzvizzExtension::begin_document() {}

void EzvizzExtension::end_document() {}

} // namespace domtex
