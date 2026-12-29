#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::postscript::math {
// The first thirteen discriminants are the immutable QuoinMath/1 wire values.
enum class Kind { row, identifier, number, oper, text, fraction, stack, radical,
    sub, sup, subsup, root, fenced,
    style, atom_class, large_operator, limits, space, choice, accent, table, table_row, style_switch, rule_fraction, numbered, variant,
    annotation }; // overset, underset, or stackrel; children are base, annotation
enum class Style { display, text, script, scriptscript };
enum class AtomClass { ord, op, bin, rel, open, close, punct, inner };
struct MathStyle {
    Style level=Style::text;
    bool cramped=false;
};
struct Node { Kind kind=Kind::row; std::string text; std::vector<Node> children; };
struct Formula { Node root; bool display=false; };
struct Metrics { double width=0, ascent=0, descent=0; };
struct TextMark { std::string text; double x=0,y=0,size=0; bool italic=false; };
struct RuleMark { double x=0,y=0,width=0,height=0; };
// Glyph identifiers refer exclusively to the face selected by the host.
struct GlyphMark {
    std::uint32_t id=0;
    std::string logical;
    double x=0,y=0,size=0,advance=0;
    double scale_x=1,scale_y=1; // fallback directional stretch, otherwise identity
};
struct Box {
    Metrics metrics;
    std::vector<TextMark> text;
    std::vector<RuleMark> rules;
    std::vector<GlyphMark> glyphs;
    double italic_correction=0;
    double accent_attachment=0;
    bool has_attachment=false;
    double ink_bottom=0,ink_top=0;
    bool has_ink=false;
};
using Measure=std::function<Metrics(std::string_view,double,bool)>;
// Font constants are fractions of one em, in OpenType MathValueRecord order.
struct FontParameters {
    double script_scale=.70, scriptscript_scale=.50;
    double delimiter_min=1.5, display_operator_min=1.2, radical_degree_raise=.60;
    std::array<double,51> constants{};
    static FontParameters defaults();
};
enum class KernCorner { top_right, top_left, bottom_right, bottom_left };
struct FontServices {
    FontParameters parameters=FontParameters::defaults();
    // If provided, resolve text into real glyph marks and exact ink metrics.
    std::function<Box(std::string_view,double,bool)> glyphs;
    std::function<Box(std::string_view,double)> inline_text;
    // Stretch to a requested extent in points (vertical: total height, horizontal: width).
    std::function<Box(std::string_view,double,double,bool)> stretch;
    std::function<double(std::uint32_t,double,KernCorner,double)> kern;
    // Optional style-aware resolver for math atoms. Takes precedence over glyphs.
    std::function<Box(std::string_view,double,bool,MathStyle)> styled_glyphs;
};
void validate(const Node&);
AtomClass atom_class(const Node&);
MathStyle script_style(MathStyle parent,bool subscript);
MathStyle fraction_style(MathStyle parent,bool denominator);
bool uses_limits(const Node&,MathStyle);
Box typeset(const Node&,double size,const Measure&);
Box typeset(const Formula&,double size,const Measure&,const FontServices& = {});
std::string mathml(const Formula&);
std::string mathml_document(const std::vector<Formula>&);
std::string linear(const Node&);
std::string linear(const Formula&);
// Versioned semantic DSC comments. No PostScript execution is needed to extract.
std::string encode_comments(const std::vector<Formula>&);
std::vector<Formula> decode_comments(std::string_view postscript);
}
