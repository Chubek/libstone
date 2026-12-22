#ifndef QUOTEX_LATEX_CORE_EXTENSION_H
#define QUOTEX_LATEX_CORE_EXTENSION_H

#include "../../extensions/extensions.h"

namespace quotex {

class LatexCoreExtension final : public Extension {
public:
    const char* name() const override;
    const char* version() const override;
    void initialize(Engine& engine) override;
};

} // namespace quotex

#endif
