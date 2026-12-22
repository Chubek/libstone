#include "boxes.h"
#include "typesetter.h"

namespace quotex {

namespace {

std::unique_ptr<TypesetNode> clone_node(const TypesetNode& node) {
    auto copy = std::make_unique<TypesetNode>();
    copy->type = node.type;
    copy->text = node.text;
    copy->value = node.value;
    for (const auto& child : node.children) {
        if (child) {
            copy->children.push_back(clone_node(*child));
        }
    }
    return copy;
}

} // namespace

struct BoxManager::Impl {};

BoxManager::BoxManager() : impl_(std::make_unique<Impl>()) {}
BoxManager::~BoxManager() = default;

std::unique_ptr<Box> BoxManager::create_box(BoxType type) {
    auto box = std::make_unique<Box>();
    box->type = type;
    return box;
}

void BoxManager::set_box_dims(Box& box, int32_t w, int32_t h, int32_t d) {
    box.width = w;
    box.height = h;
    box.depth = d;
}

std::unique_ptr<Box> BoxManager::pack_hlist(std::vector<std::unique_ptr<TypesetNode>> nodes) {
    auto box = create_box(BoxType::HBox);
    box->contents = std::move(nodes);
    box->width = static_cast<int32_t>(box->contents.size());
    return box;
}

std::unique_ptr<Box> BoxManager::pack_vlist(std::vector<std::unique_ptr<TypesetNode>> nodes) {
    auto box = create_box(BoxType::VBox);
    box->contents = std::move(nodes);
    box->height = static_cast<int32_t>(box->contents.size());
    return box;
}

std::vector<std::unique_ptr<TypesetNode>> BoxManager::unpack(const Box& box) {
    std::vector<std::unique_ptr<TypesetNode>> out;
    for (const auto& node : box.contents) {
        if (node) out.push_back(clone_node(*node));
    }
    return out;
}

void BoxManager::raise(Box& box, int32_t amount) { box.shift_amount += amount; }
void BoxManager::lower(Box& box, int32_t amount) { box.shift_amount -= amount; }
void BoxManager::move_left(Box& box, int32_t amount) { box.shift_amount -= amount; }
void BoxManager::move_right(Box& box, int32_t amount) { box.shift_amount += amount; }

} // namespace quotex
