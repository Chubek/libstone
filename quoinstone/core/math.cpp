#include "math.h"
#include "typesetter.h"
#include <sstream>

namespace quotex {

struct MathTypesetter::Impl {
    bool ot_math_enabled = true;
    std::string math_font = "latinmodern-math";
};

MathTypesetter::MathTypesetter() : impl_(std::make_unique<Impl>()) {}
MathTypesetter::~MathTypesetter() = default;

std::unique_ptr<TypesetNode> MathTypesetter::typeset_math(
    const std::vector<MathAtom>& atoms, MathStyle style) {
    auto node = std::make_unique<TypesetNode>();
    node->type = NodeType::Math;
    node->value = static_cast<int32_t>(style);
    for (const auto& atom : atoms) {
        auto child = std::make_unique<TypesetNode>();
        child->type = NodeType::Glyph;
        child->text = atom.nucleus;
        child->value = static_cast<int32_t>(atom.type);
        node->children.push_back(std::move(child));
        if (!atom.superscript.empty()) {
            auto sup = std::make_unique<TypesetNode>();
            sup->type = NodeType::Glyph;
            sup->text = atom.superscript;
            node->children.push_back(std::move(sup));
        }
        if (!atom.subscript.empty()) {
            auto sub = std::make_unique<TypesetNode>();
            sub->type = NodeType::Glyph;
            sub->text = atom.subscript;
            node->children.push_back(std::move(sub));
        }
    }
    return node;
}

void MathTypesetter::set_math_font(const std::string& family) {
    impl_->math_font = family;
}

void MathTypesetter::enable_ot_math(bool enable) {
    impl_->ot_math_enabled = enable;
}

std::string MathTypesetter::to_mathml(const std::vector<MathAtom>& atoms) {
    std::ostringstream oss;
    oss << "<math><mrow>";
    for (const auto& atom : atoms) {
        oss << "<mi>" << atom.nucleus << "</mi>";
        if (!atom.superscript.empty()) oss << "<msup>" << atom.superscript << "</msup>";
        if (!atom.subscript.empty()) oss << "<msub>" << atom.subscript << "</msub>";
    }
    oss << "</mrow></math>";
    return oss.str();
}

} // namespace quotex
