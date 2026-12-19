#include "libfront/Front.hpp"
#include <cassert>
#include <stdexcept>

using namespace firestone::front;

int main() {
    Node one{"int", "1", {}};
    Node empty{"seq", "", {}};
    Node tree{"seq", "", {one, empty}};
    auto normalized = normalize(tree);
    assert(normalized.children.size() == 2);
    auto original_report = verify(tree);
    auto normalized_report = verify(normalized);
    assert(original_report.ok() && normalized_report.ok());
    assert(original_report.types.at(0).str() == "Unit");
    assert(normalized_report.types.at(0).str() == "Unit");
    Node named{"seq", "data", {one}};
    assert(normalize(Node{"seq", "", {named}}).children.at(0) == named);
    Node tagged{"seq", "", {one}, {}, {{"key", "value"}}};
    assert(normalize(Node{"seq", "", {tagged}}).children.at(0) == tagged);
    assert(normalize(Node{"seq", "", {Node{"seq", "", {one}}}}).children.at(0) == one);

    ASTExtender ext;
    ext.define("a", [](Node n) { n.kind = "b"; return n; });
    ext.define("b", [](Node n) { n.kind = "done"; return n; });
    assert(ext.expand(Node{"a", "", {}}, 2, {0, 3}).kind == "done");
    bool rejected = false;
    try { ext.expand(Node{"a", "", {}}, 1); } catch (const std::length_error &) { rejected = true; }
    assert(rejected);

    ASTExtender generated;
    generated.define("outer", [](Node n) {
        n.kind = "done";
        n.children.push_back(Node{"inner", "", {}});
        return n;
    });
    generated.define("inner", [](Node n) { n.kind = "done"; return n; });
    assert(generated.expand(Node{"outer", "", {}}).children.at(0).kind == "done");
    rejected = false;
    try { generated.expand(Node{"outer", "", {}}, 2, {0, 10}); }
    catch (const std::length_error &) { rejected = true; }
    assert(rejected);

    assert(desugar(Node{"neg", "", {one}}).kind == "sub");
    assert(canonicalize(one, {{"int", "number"}, {"number", "literal"}}).kind == "literal");
}
