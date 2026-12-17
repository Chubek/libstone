#include "MLVM/graphics/graphics.h"

#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {

using Tree = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;

Tree own(mlvm_k_value *value)
{
    if (!value)
        throw std::bad_alloc();
    return {value, mlvm_k_free};
}

void set(mlvm_k_value *tree, const char *key, mlvm_k_value *value)
{
    if (!mlvm_k_put(tree, key, value))
        throw std::bad_alloc();
}

Tree operation(const char *name)
{
    auto op = own(mlvm_k_new(MLVM_K_OBJECT));
    set(op.get(), "op", mlvm_k_string(name));
    return op;
}

void append(mlvm_k_value *operations, Tree operation)
{
    if (!mlvm_k_push(operations, operation.release()))
        throw std::bad_alloc();
}

void paint(mlvm_k_value *operations, const char *name, const char *svg, uint32_t color)
{
    auto path = operation("vector.path");
    set(path.get(), "result", mlvm_k_string(name));
    set(path.get(), "svg", mlvm_k_string(svg));
    append(operations, std::move(path));
    auto fill = operation("vector.fill");
    set(fill.get(), "path", mlvm_k_string(name));
    set(fill.get(), "rule", mlvm_k_string("evenodd"));
    set(fill.get(), "color", mlvm_k_integer(color));
    append(operations, std::move(fill));
}

Tree scene()
{
    auto drawing = own(mlvm_k_new(MLVM_K_OBJECT));
    set(drawing.get(), "format", mlvm_k_string("mlvm.vector.v1"));
    set(drawing.get(), "width", mlvm_k_integer(193));
    set(drawing.get(), "height", mlvm_k_integer(129));
    auto operations = own(mlvm_k_new(MLVM_K_ARRAY));
    auto background = operation("vector.clear");
    set(background.get(), "color", mlvm_k_integer(0xff152533));
    append(operations.get(), std::move(background));
    paint(operations.get(), "moon",
          "M143 50 Q143 73 120 73 Q97 73 97 50 Q97 27 120 27 Q143 27 143 50Z"
          "M132 45 Q132 61 116 61 Q100 61 100 45 Q100 29 116 29 Q132 29 132 45Z",
          0xfff1cc86);
    paint(operations.get(), "hills", "M-3 100 Q43 14 112 102 Q148 63 196 85V132H-3Z",
          0xff378482);
    paint(operations.get(), "water", "M-3 109 C31 82 66 137 113 108 C148 84 158 113 196 102V132H-3Z",
          0x997ec8c2);
    set(drawing.get(), "operations", operations.release());
    return drawing;
}

const mlvm_k_value *checked(const Tree &result)
{
    const auto *status = mlvm_k_get(result.get(), "status");
    if (std::string_view(status->as.string) != "ok") {
        const auto *diagnostics = mlvm_k_get(result.get(), "diagnostics");
        const auto *message = mlvm_k_get(diagnostics->as.array.items[0], "message");
        throw std::runtime_error(message->as.string);
    }
    return mlvm_k_get(result.get(), "value");
}

void write_ppm(const char *file, const mlvm_graphics_image &image)
{
    std::ofstream output;
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.open(file, std::ios::binary);
    output << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    for (size_t i = 0; i < static_cast<size_t>(image.width) * image.height; ++i) {
        const auto pixel = image.pixels[i]; // Scene starts with an opaque clear.
        const unsigned char rgb[] = {
            static_cast<unsigned char>(pixel >> 16),
            static_cast<unsigned char>(pixel >> 8),
            static_cast<unsigned char>(pixel),
        };
        output.write(reinterpret_cast<const char *>(rgb), sizeof(rgb));
    }
    output.close();
}

} // namespace

int main(int argc, char **argv)
{
    if (argc != 3 || (std::string_view(argv[1]) != "cpu" && std::string_view(argv[1]) != "compute")) {
        std::cerr << "usage: mlvm_graphics_render cpu|compute OUTPUT.ppm\n";
        return 2;
    }
    struct Image {
        mlvm_graphics_image value{};
        ~Image() { mlvm_graphics_image_free(&value); }
    } image;
    try {
        auto payload = own(mlvm_k_new(MLVM_K_OBJECT));
        set(payload.get(), "scene", scene().release());
        set(payload.get(), "target", mlvm_k_string(argv[1]));
        auto plan = own(mlvm_graphics_run("lower", payload.get()));
        auto result = own(mlvm_graphics_render(checked(plan), &image.value));
        checked(result);
        write_ppm(argv[2], image.value);
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "mlvm_graphics_render: " << error.what() << '\n';
        return 1;
    }
}
