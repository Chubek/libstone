#ifndef DOMTEX_CORE_BOXES_H
#define DOMTEX_CORE_BOXES_H

#include <memory>
#include <vector>
#include <cstdint>

namespace domtex {

struct TypesetNode;

// Box types
enum class BoxType {
    HBox,
    VBox,
    VTop,
};

struct Box {
    BoxType type;
    int32_t width = 0;
    int32_t height = 0;
    int32_t depth = 0;
    int32_t shift_amount = 0;
    std::vector<std::unique_ptr<TypesetNode>> contents;
};

class BoxManager {
public:
    BoxManager();
    ~BoxManager();

    // Create a new box
    std::unique_ptr<Box> create_box(BoxType type);

    // Set box dimensions
    void set_box_dims(Box& box, int32_t w, int32_t h, int32_t d);

    // Pack a horizontal list into an hbox
    std::unique_ptr<Box> pack_hlist(std::vector<std::unique_ptr<TypesetNode>> nodes);

    // Pack a vertical list into a vbox
    std::unique_ptr<Box> pack_vlist(std::vector<std::unique_ptr<TypesetNode>> nodes);

    // Unpack a box into its node list
    std::vector<std::unique_ptr<TypesetNode>> unpack(const Box& box);

    // Box transformations
    void raise(Box& box, int32_t amount);
    void lower(Box& box, int32_t amount);
    void move_left(Box& box, int32_t amount);
    void move_right(Box& box, int32_t amount);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
