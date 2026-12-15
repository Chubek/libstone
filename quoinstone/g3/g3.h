#ifndef DOMTEX_G3_G3_H
#define DOMTEX_G3_G3_H

// G3 — DOMTeX graphics data plane.
//
// Pure C++ with no Domscript dependency: parses an ezvizz control-plane
// event stream and renders it for one named backend.
//
// Event grammar (line based, first line is always the header):
//
//   stream  := "ezvizz 1" line*          (stops at "end" or EOF)
//   canvas  := "canvas" number number
//   stroke  := "stroke" color number     (color + width)
//   fill    := "fill" color
//   color   := "#rrggbb" | "none"
//   line    := "line" n n n n
//   rect    := "rect" n n n n            (x y w h)
//   circle  := "circle" n n n            (cx cy r)
//   ellipse := "ellipse" n n n n         (cx cy rx ry)
//   polygon := "polygon" n n (n n)+
//   polyline:= "polyline" n n (n n)*
//   arrow   := "arrow" n n n n n         (x1 y1 x2 y2 headsize)
//   quad    := "quad" n n n n n n        (quadratic bezier)
//   bezier  := "bezier" n n n n n n n n  (cubic bezier)
//   spline  := "spline" n n (n n)+       (Catmull-Rom, lowered by G3)
//   text    := "text" n n n anchor quoted  (x y size anchor string)
//   label   := "label" n n quoted        (x y string, small text)
//   anchor  := "start" | "middle" | "end"
//   quoted  := '"' ( '\"' | '\\' | '\n' | [^"\\] )* '"'
//
// Backends: "svg" (embeddable fragment), "pdf" (content-stream
// snippet, y-flipped to a top-left canvas), "text" (ASCII art).

#include <string>

namespace g3 {

struct RenderResult {
    bool ok = false;
    std::string output;
    std::string error;
};

// Render an event stream for a backend. Never throws.
RenderResult render(const std::string& events, const std::string& backend);

// Backend names accepted by render().
bool has_backend(const std::string& backend);

} // namespace g3

#endif // DOMTEX_G3_G3_H
