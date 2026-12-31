#ifndef ASDL_TYPED_AST_HPP
#define ASDL_TYPED_AST_HPP
#include <asdl/rewrite.hpp>
#include <asdl/schema.hpp>
#include <set>

namespace asdl {
// Results are owned snapshots, never references into a mutable model.
// apply() rechecks the supplied snapshot, including explicit annotations.
// Semantic types are nominal constructors with structural generic arguments.
struct TypedAST {
    rewrite::Term tree;
    std::string type;
    std::set<std::string> effects;
    std::size_t nodes=0;
    bool pure() const noexcept { return effects.empty(); }
};
class TypedModel {
public:
    // The model is a strict (model (type ...) (signature ...) ...) expression.
    // Embedded executable ASDL refinements require the legacy hook engine and
    // are intentionally rejected by this native profile.
    TypedModel(Schema schema, std::string_view model, rewrite::Limits limits={});
    // Infer annotations only when they are '_'; verify every explicit one.
    TypedAST check(const rewrite::Term& root, rewrite::Limits limits={}) const;
    // Revalidates the input and proposal. No mutation or partial commit.
    TypedAST apply(const rewrite::Term& root,std::string_view provider,
                   std::string_view source,std::string_view language={},
                   rewrite::Limits limits={}) const;
private:
    struct Input { std::string mode; rewrite::Term type; };
    struct Signature {
        rewrite::Term result;
        std::map<std::string,Input> fields;
        std::set<std::string> effects{"unknown"};
    };
    Schema schema_;
    std::map<std::string,std::size_t> types_;
    std::map<std::pair<std::string,std::string>,Signature> signatures_;
    TypedAST check_impl(const rewrite::Term&,rewrite::Limits,bool infer) const;
};
}
#endif
