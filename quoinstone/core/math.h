#ifndef DOMTEX_CORE_MATH_H
#define DOMTEX_CORE_MATH_H

#include <memory>
#include <vector>
#include <string>
#include <cstdint>

namespace domtex {

struct TypesetNode;

// Math styles
enum class MathStyle {
    Display,
    DisplayCramped,
    Text,
    TextCramped,
    Script,
    ScriptCramped,
    ScriptScript,
    ScriptScriptCramped,
};

// Math atom types
enum class MathAtomType {
    Ord,
    Op,
    Bin,
    Rel,
    Open,
    Close,
    Punct,
    Inner,
    Under,
    Over,
    Accent,
    Radical,
    VCenter,
    Fraction,
    Choice,
};

struct MathAtom {
    MathAtomType type;
    MathStyle style;
    std::string nucleus; // The main symbol
    std::string superscript;
    std::string subscript;
    // TODO: OpenType Math table support
};

class MathTypesetter {
public:
    MathTypesetter();
    ~MathTypesetter();

    // Typeset a math formula
    std::unique_ptr<TypesetNode> typeset_math(const std::vector<MathAtom>& atoms,
                                              MathStyle style);

    // Set math parameters
    void set_math_font(const std::string& family);

    // OpenType Math table support
    void enable_ot_math(bool enable);

    // MathML export
    std::string to_mathml(const std::vector<MathAtom>& atoms);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
