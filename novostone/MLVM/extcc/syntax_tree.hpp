#ifndef MLVM_EXTCC_SYNTAX_TREE_HPP
#define MLVM_EXTCC_SYNTAX_TREE_HPP

#include "../ffi/service_records.hpp"

#include <map>
#include <set>

namespace mlvm::ilkern::detail::records {

inline mlvm_k_kind attribute_type(std::string_view type)
{
    if (type == "string")
        return MLVM_K_STRING;
    if (type == "integer")
        return MLVM_K_INTEGER;
    if (type == "number")
        return MLVM_K_NUMBER;
    if (type == "bool")
        return MLVM_K_BOOL;
    throw std::invalid_argument("unsupported AST attribute type: " + std::string(type));
}

struct TreeSchema {
    struct Definition {
        std::string_view extension;
        std::vector<std::string_view> children;
        std::map<std::string_view, mlvm_k_kind> attributes;
    };

    std::map<std::string_view, Definition> nodes;
    std::map<std::string_view, std::string_view> productions;

    explicit TreeSchema(Node input)
    {
        for (auto entry : sequence(get(input, "nodes"), "node definitions")) {
            const auto kind = name(get(entry, "kind"), "node kind");
            Definition definition{};
            if (const auto *extension = get(entry, "extension"))
                definition.extension = name(extension, "extension owner");
            for (auto child : sequence(get(entry, "children"), "child definitions", 64))
                definition.children.push_back(name(child, "child kind"));
            if (const auto *attributes = get(entry, "attributes")) {
                require(attributes, MLVM_K_OBJECT, "attribute definitions");
                if (attributes->as.object.len > 128)
                    throw std::invalid_argument("too many attributes on a node kind");
                for (size_t i = 0; i < attributes->as.object.len; ++i) {
                    const std::string_view key = attributes->as.object.keys[i];
                    if (key.empty())
                        throw std::invalid_argument("empty AST attribute name");
                    definition.attributes.emplace(key,
                        attribute_type(name(attributes->as.object.values[i], "attribute type")));
                }
            }
            if (!nodes.emplace(kind, std::move(definition)).second)
                throw std::invalid_argument("duplicate AST node kind: " + std::string(kind));
        }
        for (const auto &[kind, definition] : nodes)
            for (auto child : definition.children)
                node(child);
        if (const auto *registered = get(input, "productions")) {
            for (auto production : sequence(registered, "AST productions")) {
                const auto id = name(get(production, "id"), "production id");
                const auto kind = name(get(production, "node"), "production node kind");
                node(kind);
                if (!productions.emplace(id, kind).second)
                    throw std::invalid_argument("duplicate AST production id: " + std::string(id));
            }
        }
    }

    const Definition &node(std::string_view kind) const
    {
        const auto found = nodes.find(kind);
        if (found == nodes.end())
            throw std::invalid_argument("unknown AST node kind: " + std::string(kind));
        return found->second;
    }

    std::string_view produced_kind(std::string_view id) const
    {
        const auto found = productions.find(id);
        if (found == productions.end())
            throw std::invalid_argument("unknown AST production: " + std::string(id));
        return found->second;
    }
};

inline constexpr size_t tree_depth_limit = 64;

template<typename Visitor>
void visit_tree(const TreeSchema &schema, Node value, std::vector<size_t> &path, size_t &count, Visitor &visit)
{
    if (path.size() >= tree_depth_limit || ++count > record_limit)
        throw std::invalid_argument("AST exceeds supported tree bounds");
    const auto kind = name(get(value, "kind"), "node kind");
    const auto &definition = schema.node(kind);
    const auto *attributes = get(value, "attributes");
    if (attributes)
        require(attributes, MLVM_K_OBJECT, "node attributes");
    if ((attributes ? attributes->as.object.len : 0) != definition.attributes.size())
        throw std::invalid_argument("missing or unexpected AST attributes");
    for (const auto &[attribute, type] : definition.attributes)
        require(get(attributes, attribute), type, attribute);
    if (const auto *production = get(value, "production"))
        if (schema.produced_kind(name(production, "production id")) != kind)
            throw std::invalid_argument("production does not construct its declared node kind");
    const auto children = sequence(get(value, "children"), "AST children", 64);
    if (children.size() != definition.children.size())
        throw std::invalid_argument("AST node has the wrong number of children");
    visit(value, definition, path);
    for (size_t i = 0; i < children.size(); ++i) {
        if (text(get(children[i], "kind")) != definition.children[i])
            throw std::invalid_argument("AST child has the wrong node kind");
        path.push_back(i);
        visit_tree(schema, children[i], path, count, visit);
        path.pop_back();
    }
}

template<typename Visitor>
void walk_tree(const TreeSchema &schema, Node root, Visitor visit)
{
    std::vector<size_t> path;
    size_t count = 0;
    visit_tree(schema, root, path, count, visit);
}

inline void validate_tree(const TreeSchema &schema, Node root)
{
    walk_tree(schema, root, [](Node, const TreeSchema::Definition &, const auto &) {});
}

inline Value read_preorder(const TreeSchema &schema, std::span<const mlvm_k_value *const> &input,
                           size_t depth)
{
    if (input.empty() || depth >= tree_depth_limit)
        throw std::invalid_argument("incomplete or over-nested AST preorder data");
    const auto *record = require(input.front(), MLVM_K_OBJECT, "serialized AST node");
    input = input.subspan(1);
    const auto &definition = schema.node(name(get(record, "kind"), "serialized node kind"));
    if (get(record, "children"))
        throw std::invalid_argument("serialized AST nodes cannot contain nested children");
    auto node = clone(record);
    auto children = array();
    for (size_t i = 0; i < definition.children.size(); ++i)
        push(children.get(), read_preorder(schema, input, depth + 1));
    put(node.get(), "children", std::move(children));
    return node;
}

inline Value syntax_tree(std::string_view operation, Node source)
{
    if (operation != "define_extension_node" && operation != "register_production" &&
        operation != "compose_tree" && operation != "query_extension_nodes" &&
        operation != "validate_extension_schema" && operation != "serialize_tree" &&
        operation != "deserialize_tree" && operation != "rewrite_extension_subtree")
        return {};
    const auto *input = get(source, "schema");
    const TreeSchema schema(input);
    if (operation == "define_extension_node" || operation == "register_production") {
        auto output = clone(input);
        const bool production = operation == "register_production";
        const auto list_key = production ? "productions" : "nodes";
        const auto entry_key = production ? "production" : "node";
        if (!get(output.get(), list_key))
            put(output.get(), list_key, array());
        push(get(output.get(), list_key), clone(require(get(source, entry_key), MLVM_K_OBJECT, entry_key)));
        TreeSchema(output.get());
        return wrap("schema", std::move(output));
    }
    if (operation == "validate_extension_schema") {
        if (const auto *tree = get(source, "tree"))
            validate_tree(schema, tree);
        auto result = wrap("valid", boolean(true));
        put(result.get(), "node_kinds", integer(schema.nodes.size()));
        put(result.get(), "productions", integer(schema.productions.size()));
        return result;
    }
    if (operation == "compose_tree") {
        const auto id = name(get(source, "production"), "production id");
        auto tree = wrap("kind", string(schema.produced_kind(id)));
        put(tree.get(), "production", string(id));
        put(tree.get(), "children", clone(require(get(source, "children"), MLVM_K_ARRAY, "AST children")));
        if (const auto *attributes = get(source, "attributes"))
            put(tree.get(), "attributes", clone(attributes));
        validate_tree(schema, tree.get());
        return wrap("tree", std::move(tree));
    }
    constexpr std::string_view format = "mlvm.xst.preorder.v1";
    if (operation == "deserialize_tree") {
        const auto *serialized = get(source, "serialized");
        if (text(get(serialized, "format")) != format)
            throw std::invalid_argument("unknown serialized AST format");
        auto input_nodes = sequence(get(serialized, "nodes"), "AST preorder nodes");
        auto tree = read_preorder(schema, input_nodes, 0);
        if (!input_nodes.empty())
            throw std::invalid_argument("trailing AST preorder nodes");
        validate_tree(schema, tree.get());
        return wrap("tree", std::move(tree));
    }
    const auto *tree = get(source, "tree");
    if (operation == "serialize_tree") {
        auto preorder = array();
        walk_tree(schema, tree, [&](Node node, const TreeSchema::Definition &, const auto &) {
            auto encoded = object();
            for (size_t i = 0; i < node->as.object.len; ++i) {
                const std::string_view key = node->as.object.keys[i];
                if (key != "children")
                    put(encoded.get(), key, clone(node->as.object.values[i]));
            }
            push(preorder.get(), std::move(encoded));
        });
        auto serialized = wrap("format", string(format));
        put(serialized.get(), "nodes", std::move(preorder));
        return wrap("serialized", std::move(serialized));
    }
    if (operation == "query_extension_nodes") {
        const auto extension = name(get(source, "extension"), "extension owner");
        auto nodes = array();
        walk_tree(schema, tree, [&](Node node, const TreeSchema::Definition &type, const auto &path) {
            if (type.extension != extension)
                return;
            auto indices = array();
            for (auto index : path)
                push(indices.get(), integer(index));
            auto result = wrap("path", std::move(indices));
            put(result.get(), "kind", clone(get(node, "kind")));
            push(nodes.get(), std::move(result));
        });
        return wrap("nodes", std::move(nodes));
    }

    validate_tree(schema, tree);
    const auto *replacement = get(source, "replacement");
    validate_tree(schema, replacement);
    const auto path = sequence(get(source, "path"), "subtree path", tree_depth_limit - 1);
    if (path.empty())
        return wrap("tree", clone(replacement));
    auto output = clone(tree);
    auto *node = output.get();
    for (size_t depth = 0; depth < path.size(); ++depth) {
        const auto index = nonnegative(path[depth], "child index");
        auto *children = get(node, "children");
        if (static_cast<unsigned long long>(index) >= children->as.array.len)
            throw std::invalid_argument("subtree path is outside the tree");
        auto *&child = children->as.array.items[static_cast<size_t>(index)];
        if (depth + 1 == path.size()) {
            auto value = clone(replacement);
            mlvm_k_free(child);
            child = value.release();
        }
        node = child;
    }
    validate_tree(schema, output.get());
    return wrap("tree", std::move(output));
}

} // namespace mlvm::ilkern::detail::records

#endif
