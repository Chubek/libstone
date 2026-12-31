#include "MLVM/graphics/graphics.h"
#include "MLVM/ir/compiler_detail.hpp"

#include <algorithm>
#include <cstdlib>
#include <iostream>

namespace {

using namespace mlvm::ilkern::detail;

void check(bool result, const char *description)
{
    if (!result) {
        std::cerr << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

void status(const Value &result, const char *expected)
{
    const auto *actual = get(result.get(), "status");
    check(text(actual) == expected, "unexpected graphics result status");
    const auto *diagnostics = get(result.get(), "diagnostics");
    check(diagnostics && diagnostics->kind == MLVM_K_ARRAY, "missing diagnostic array");
    if (text(actual) == "error")
        check(diagnostics->as.array.len == 1, "expected one error diagnostic");
}

Value op(std::string_view code)
{
    auto result = object();
    put(result.get(), "op", string(code));
    return result;
}

void path(mlvm_k_value *operations, std::string_view name, std::string_view svg)
{
    auto item = op("vector.path");
    put(item.get(), "result", string(name));
    put(item.get(), "svg", string(svg));
    push(operations, std::move(item));
}

void fill(mlvm_k_value *operations, std::string_view name, uint32_t color, std::string_view rule)
{
    auto item = op("vector.fill");
    put(item.get(), "path", string(name));
    put(item.get(), "color", integer(color));
    put(item.get(), "rule", string(rule));
    put(item.get(), "samples", integer(3));
    push(operations, std::move(item));
}

Value scene_with(Value operations)
{
    auto scene = object();
    put(scene.get(), "format", string("mlvm.vector.v1"));
    put(scene.get(), "width", integer(35));
    put(scene.get(), "height", integer(21));
    put(scene.get(), "operations", std::move(operations));
    return scene;
}

Value plan(const Value &scene, std::string_view target)
{
    auto payload = object();
    put(payload.get(), "scene", clone(scene.get()));
    put(payload.get(), "target", string(target));
    auto result = owned(mlvm_graphics_run("lower", payload.get()));
    status(result, "ok");
    return clone(get(result.get(), "value"));
}

struct Image {
    mlvm_graphics_image value{};
    ~Image() { mlvm_graphics_image_free(&value); }

    uint32_t pixel(int x, int y) const { return value.pixels[y * value.width + x]; }
};

void render(const Value &plan, Image &image)
{
    status(owned(mlvm_graphics_render(plan.get(), &image.value)), "ok");
    check(image.value.width == 35 && image.value.height == 21, "wrong surface extent");
}

void test_render()
{
    auto operations = array();
    auto clear = op("vector.clear");
    put(clear.get(), "color", integer(0xff102030));
    push(operations.get(), std::move(clear));
    path(operations.get(), "compound", "M-2 1H32V20H-2Z M5 5H24V16H5Z");
    fill(operations.get(), "compound", 0xff204080, "evenodd");
    path(operations.get(), "overlap", "M15 10H40V19H15Z");
    fill(operations.get(), "overlap", 0x80ff0000, "nonzero");
    path(operations.get(), "curve", "M27.25 1.5Q36 -3 34.75 4C29 8 26 6 27.25 1.5Z");
    fill(operations.get(), "curve", 0xfff0d080, "nonzero");

    auto scene = scene_with(std::move(operations));
    status(owned(mlvm_graphics_run("verify", scene.get())), "ok");
    auto cpu_plan = plan(scene, "cpu");
    auto compute_plan = plan(scene, "compute");
    check(items(get(compute_plan.get(), "paths")).size() == 3, "missing flattened paths");
    const auto paths = items(get(compute_plan.get(), "paths"));
    check(items(paths[2]).size() > 4, "curves were not flattened");
    const auto grid = items(get(compute_plan.get(), "grid"));
    check(grid.size() == 2 && grid[0]->as.integer == 3 && grid[1]->as.integer == 2,
          "wrong workgroup grid");
    const auto commands = items(get(compute_plan.get(), "commands"));
    check(commands.size() == 4 && text(get(commands[3], "op")) == "compute.dispatch" &&
          text(get(commands[3], "kernel")) == "fill", "wrong dispatch command sequence");

    Image cpu, compute;
    render(cpu_plan, cpu);
    render(compute_plan, compute);
    check(std::equal(cpu.value.pixels, cpu.value.pixels + 35 * 21, compute.value.pixels),
          "CPU and compute pictures differ");
    check(cpu.pixel(0, 0) == 0xff102030 && cpu.pixel(0, 2) == 0xff204080,
          "clear or clipped path has wrong color");
    check(cpu.pixel(6, 6) == 0xff102030, "even-odd hole was painted");
    check(cpu.pixel(16, 10) == 0xff881018, "overlay over clear has wrong alpha blend");
    check(cpu.pixel(16, 16) == 0xff902040, "overlapping paints are not in painter order");
    check(cpu.pixel(34, 18) == 0xff881018, "partial edge workgroup was missed");
    check(cpu.pixel(34, 20) == 0xff102030, "partial edge workgroup exceeded final draw bounds");

    auto nonzero = clone(scene.get());
    auto *fill_op = get(nonzero.get(), "operations")->as.array.items[2];
    put(fill_op, "rule", string("nonzero"));
    Image winding;
    render(plan(nonzero, "cpu"), winding);
    check(winding.pixel(6, 6) == 0xff204080, "nonzero winding should fill same-oriented contour");

    put(compute_plan.get(), "grid", array());
    Image rejected;
    status(owned(mlvm_graphics_render(compute_plan.get(), &rejected.value)), "error");
    check(!rejected.value.pixels && !rejected.value.width, "failed plan published pixels");
    auto *fill_command = get(cpu_plan.get(), "commands")->as.array.items[1];
    put(fill_command, "path", integer(999));
    status(owned(mlvm_graphics_render(cpu_plan.get(), &rejected.value)), "error");
    check(!rejected.value.pixels && !rejected.value.height, "invalid resource published pixels");
}

void test_rejections()
{
    auto operations = array();
    fill(operations.get(), "missing", 0xffffffff, "nonzero");
    status(owned(mlvm_graphics_run("verify", scene_with(std::move(operations)).get())), "error");
    operations = array();
    path(operations.get(), "invalid", "M0 0 A1 1 0 0 0 2 2");
    status(owned(mlvm_graphics_run("verify", scene_with(std::move(operations)).get())), "error");
    operations = array();
    path(operations.get(), "duplicate", "M0 0 L1 1");
    path(operations.get(), "duplicate", "M0 0 L1 1");
    status(owned(mlvm_graphics_run("verify", scene_with(std::move(operations)).get())), "error");

    auto empty = scene_with(array());
    Image image;
    render(plan(empty, "compute"), image);
    check(image.pixel(0, 0) == 0 && image.pixel(34, 20) == 0, "empty scene is not transparent");
    status(owned(mlvm_graphics_render(plan(empty, "cpu").get(), &image.value)), "error");
    check(image.value.pixels != nullptr, "nonempty caller-owned image was modified");
}

} // namespace

int main()
{
    status(owned(mlvm_graphics_run("list_dialects", nullptr)), "ok");
    test_render();
    test_rejections();
}
