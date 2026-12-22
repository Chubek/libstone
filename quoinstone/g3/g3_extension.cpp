#include "g3_extension.h"

#include "../extensions/extensions.h"

namespace quotex {

G3Extension::G3Extension() = default;

const char* G3Extension::name() const { return "g3"; }

const char* G3Extension::version() const { return "0.1.0"; }

void G3Extension::initialize(Engine& engine) { (void)engine; }

void G3Extension::shutdown() {}

} // namespace quotex
