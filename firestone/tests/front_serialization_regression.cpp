#include "libfront/ASTDeserializer.hpp"
#include "libfront/ASTSerializer.hpp"
#include <cassert>

using namespace firestone::front;

template <class Exception, class F> void rejects(F f) {
    bool rejected = false;
    try {
        f();
    } catch (const Exception &) {
        rejected = true;
    }
    assert(rejected);
}

int main() {
    Node root{"root", std::string("a:\0b", 4), {}, {"file", 2, 4}, {{"", "v"}, {"x", "y"}}};
    root.children.push_back(Node{"first", "", {}});
    root.children.push_back(Node{"second", "", {}});
    root.children[0].children.push_back(Node{"nested", "", {}});
    auto encoded = serialize(root);
    assert(deserialize(encoded) == root);
    assert(serialize(deserialize(encoded)) == encoded);
    for (Id i = 0; i < encoded.size(); ++i)
        rejects<std::invalid_argument>([&] { deserialize(encoded.substr(0, i)); });
    rejects<std::invalid_argument>([&] { deserialize(encoded + "x"); });
    rejects<std::invalid_argument>([] { deserialize("LF1:1:a0:0:0:0:2:1:k1:v1:k1:w0:"); });
    rejects<std::invalid_argument>([] { deserialize("LF1:1:a0:0:2:1:0:0:"); });
    rejects<std::invalid_argument>([] { deserialize("LF1:999999999999999999999999999999:"); });
    rejects<std::length_error>([&] { serialize(root, {1, 4}); });
    rejects<std::length_error>([&] { deserialize(encoded, {1, 4}); });
    rejects<std::length_error>([&] { serialize(root, {2, 3}); });
    rejects<std::length_error>([&] { deserialize(encoded, {2, 3}); });
    assert(deserialize(serialize(root, {2, 4}), {2, 4}) == root);

    constexpr Id depth = 50000;
    Node deep{"n", "", {}};
    Node *node = &deep;
    for (Id i = 0; i < depth; ++i) {
        node->children.emplace_back();
        node = &node->children.back();
        node->kind = "n";
    }
    auto deep_encoded = serialize(deep, {depth, depth + 1});
    auto copy = deserialize(deep_encoded, {depth, depth + 1});
    assert(copy == deep);
    assert(serialize(copy, {depth, depth + 1}) == deep_encoded);
    rejects<std::invalid_argument>([&] { deserialize(deep_encoded + "x", {depth, depth + 1}); });

    Node cloned(deep);
    assert(cloned == deep);
    node->tags["changed"] = "source only";
    assert(!(cloned == deep));
    cloned = deep;
    assert(cloned == deep);

    Node branched{"root", "", {}};
    branched.children.push_back(std::move(deep));
    branched.children.push_back(Node{"other"});
    branched = branched.children.front();
    assert(branched == cloned);
}
