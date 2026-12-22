#ifndef DOMTEX_EZVIZZ_EZVIZZ_H
#define DOMTEX_EZVIZZ_EZVIZZ_H

// ezvizz — DOMTeX low-level visualization plugin (control plane).
//
// Domscript authors build pictures with the `domtex.ezvizz` module
// (primitives: canvas, line, rect, circle, ellipse, polygon,
// polyline, arrow, quad, bezier, spline, text, label; QoL: stroke,
// fill, clear, render, scene). Each primitive appends one line to a
// per-document event buffer; see g3/g3.h for the grammar.
//
// ezvizz_render_events() is the shim from the control plane to the
// data plane: it hands the buffered event stream to G3, which
// compiles it for the requested backend ("svg", "pdf", "text").
// G3 itself never touches Domscript.

#include <string>

#include "../extensions/extensions.h"

namespace domtex {

class Engine;

// Shim: compile an ezvizz event stream for a G3 backend.
// Returns true and fills rendered on success; otherwise returns
// false and fills error.
bool ezvizz_render_events(const std::string& events,
                          const std::string& backend, std::string& rendered,
                          std::string& error);

// Built-in extension shell: advertises ezvizz and participates in
// document lifecycle. Registered as "ezvizz".
class EzvizzExtension : public Extension {
public:
    EzvizzExtension();
    const char* name() const override;
    const char* version() const override;
    void initialize(Engine& engine) override;
    void shutdown() override;
    void begin_document() override;
    void end_document() override;
};

} // namespace domtex

#endif // DOMTEX_EZVIZZ_EZVIZZ_H
