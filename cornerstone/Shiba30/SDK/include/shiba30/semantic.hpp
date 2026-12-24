#pragma once
#include <set>
#include <shiba30/declarations.hpp>
#include <shiba30/diagnostics.hpp>
#include <shiba30/symbols.hpp>
namespace shiba30 {
class semantic_model {
    syntax_snapshot tree;
    symbol_table table;
    std::map<sh_id, c_type> types;
    std::vector<diagnostic> messages;
    string file;
    void visit(sh_id id, sh_id parent, unsigned depth) {
        if (depth > 1024)
            throw error("semantic traversal depth exceeded");
        auto &n = tree.get(id);
        auto &k = n.kind;
        if (k == "function" || k == "binding" || k == "parameter") {
            if (!n.text.empty())
                table.define(n.text, id);
            types[id] = tree.declared_type(k == "binding" ? parent : id, id);
        }
        if (k == "identifier") {
            auto def = table.reference(n.text, id);
            if (def == SH_NONE)
                messages.push_back({severity::warning,
                                    "unresolved",
                                    "unresolved identifier " + n.text,
                                    {file, n.begin, n.end}});
            else if (tree.get(def).kind != "function")
                types[id] = type_of(def);
        }
        bool scope = k == "function" || k == "compound" || k == "for";
        if (scope)
            table.enter();
        if (k == "parameters" && parent != SH_NONE && !function_declarators.contains(parent)) {
            scope = true;
            table.enter();
        }
        if (k == "function")
            function_declarators.insert(tree.child(id, "declarator"));
        if (k != "struct" && k != "union")
            for (auto c : n.children)
                visit(c, id, depth + 1);
        if (scope)
            table.leave();
        if (n.children.empty()) {
            if (k == "number" && n.text.find_first_not_of("0123456789") == string::npos) {
                int v;
                auto end = n.text.data() + n.text.size();
                auto r = std::from_chars(n.text.data(), end, v);
                if (r.ec == std::errc{} && r.ptr == end)
                    types[id] = {scalar_kind::integer};
            }
            if (k == "character")
                types[id] = {scalar_kind::integer};
            return;
        }
        auto first = n.children.front();
        auto a = type_of(first);
        if (k == "assignment" || k == "group" || k == "postfix")
            types[id] = a;
        if (k == "unary") {
            if (n.text == "&" && a.known() && !a.extent)
                types[id] = a.address();
            else if (n.text == "*" && a.pointers)
                types[id] = a.element();
            else if (n.text == "!")
                types[id] = {scalar_kind::integer};
            else if (a.base == scalar_kind::integer && !a.pointers)
                types[id] = a;
        }
        if (k == "subscript" && (a.extent || a.pointers))
            types[id] = a.element();
        if (k == "call") {
            auto d = table.declaration_of(first);
            if (d != SH_NONE && tree.get(d).kind == "function")
                types[id] = type_of(d);
        }
        if (k == "binary") {
            auto b = type_of(n.children.back());
            if (n.text == ",")
                types[id] = b;
            else if (n.text == "==" || n.text == "!=" || n.text == "<" || n.text == ">" ||
                     n.text == "<=" || n.text == ">=" || n.text == "&&" || n.text == "||")
                types[id] = {scalar_kind::integer};
            else if (a == b && a.integral() && a.base >= scalar_kind::integer)
                types[id] = a;
        }
    }
    std::set<sh_id> function_declarators;

  public:
    explicit semantic_model(translation t, string filename = "<input>")
        : tree(t), file(std::move(filename)) {
        visit(tree.root(), SH_NONE, 0);
    }
    const syntax_snapshot &syntax() const { return tree; }
    const symbol_table &symbols() const { return table; }
    c_type type_of(sh_id id) const {
        auto p = types.find(id);
        return p == types.end() ? c_type{} : p->second;
    }
    auto functions() const { return tree.functions(); }
    auto references_to(sh_id id) const { return table.references_to(id); }
    const auto &diagnostics() const { return messages; }
};
} // namespace shiba30
