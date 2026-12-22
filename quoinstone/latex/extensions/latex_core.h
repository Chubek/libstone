#ifndef DOMTEX_LATEX_CORE_EXTENSION_H
#define DOMTEX_LATEX_CORE_EXTENSION_H

#include "../../extensions/extensions.h"

namespace domtex {

class LatexCoreExtension final : public Extension {
public:
    const char* name() const override;
    const char* version() const override;
    void initialize(Engine& engine) override;
};

} // namespace domtex

#endif
