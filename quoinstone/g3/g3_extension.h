#ifndef DOMTEX_G3_EXTENSION_H
#define DOMTEX_G3_EXTENSION_H

// G3 extension shell: advertises the graphics data plane and
// participates in document lifecycle. Registered as "g3".
// The renderer itself lives in g3/g3.h and has no Domscript
// dependency.

#include <string>

#include "../extensions/extensions.h"

namespace domtex {

class Engine;

class G3Extension : public Extension {
public:
    G3Extension();
    const char* name() const override;
    const char* version() const override;
    void initialize(Engine& engine) override;
    void shutdown() override;
};

} // namespace domtex

#endif // DOMTEX_G3_EXTENSION_H
