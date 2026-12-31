#include "graphics.h"
#include "millstone.h"

#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <span>
#include <unordered_map>
#include <utility>

namespace {

using mlvm::ilkern::detail::Value;
using mlvm::ilkern::detail::array;
using mlvm::ilkern::detail::boolean;
using mlvm::ilkern::detail::get;
using mlvm::ilkern::detail::integer;
using mlvm::ilkern::detail::object;
using mlvm::ilkern::detail::owned;
using mlvm::ilkern::detail::push;
using mlvm::ilkern::detail::put;
using mlvm::ilkern::detail::string;
using mlvm::ilkern::detail::text;
using Node = const mlvm_k_value *;
using Path = std::unique_ptr<mlvm_graphics_path, decltype(&mlvm_graphics_path_free)>;

constexpr std::string_view scene_format = "mlvm.vector.v1";
constexpr std::string_view plan_format = "mlvm.graphics.plan.v1";
constexpr int tile_size = 16;
constexpr int max_extent = 2048;
constexpr size_t max_operations = 1024;
constexpr size_t max_svg_bytes = 256 * 1024;
constexpr size_t max_scene_points = 65536;
constexpr uint64_t max_work = 256 * 1024 * 1024;

struct Extent {
    int width;
    int height;
    size_t pixels() const { return static_cast<size_t>(width) * height; }
};

struct Command {
    uint32_t color;
    size_t path{};
    bool evenodd{};
    unsigned samples{}; // Zero denotes a clear.
};

struct Plan {
    Extent size;
    bool compute;
    std::vector<Path> paths;
    std::vector<Command> commands;
    size_t points{};
    uint64_t work{};
};

long long bounded_int(Node node, long long lo, long long hi, std::string_view field)
{
    if (!node || node->kind != MLVM_K_INTEGER || node->as.integer < lo ||
        node->as.integer > hi)
        throw std::invalid_argument(std::string(field) + " is not an integer in range");
    return node->as.integer;
}

Extent extent(Node node)
{
    return {
        static_cast<int>(bounded_int(get(node, "width"), 1, max_extent, "width")),
        static_cast<int>(bounded_int(get(node, "height"), 1, max_extent, "height")),
    };
}

std::span<mlvm_k_value *const> records(Node value, size_t max_count, std::string_view field)
{
    if (!value || value->kind != MLVM_K_ARRAY || value->as.array.len > max_count)
        throw std::invalid_argument(std::string(field) + " must be an array within the size limit");
    return {value->as.array.items, value->as.array.len};
}

double coordinate(Node value)
{
    if (value && value->kind == MLVM_K_INTEGER)
        return static_cast<double>(value->as.integer);
    if (value && value->kind == MLVM_K_NUMBER && std::isfinite(value->as.number))
        return value->as.number;
    throw std::invalid_argument("path coordinates must be finite numbers");
}

Path make_path()
{
    Path path(mlvm_graphics_path_new(), mlvm_graphics_path_free);
    if (!path)
        throw std::bad_alloc();
    return path;
}

void add_path(Plan &plan, Path path)
{
    plan.points += mlvm_graphics_path_count(path.get());
    if (plan.points > max_scene_points)
        throw std::invalid_argument("flattened paths exceed the scene point limit");
    plan.paths.push_back(std::move(path));
}

Extent workgroups(Extent size)
{
    return {(size.width + tile_size - 1) / tile_size, (size.height + tile_size - 1) / tile_size};
}

void add_command(Plan &plan, Command command)
{
    const uint64_t pixels = plan.size.pixels();
    plan.work += pixels;
    if (command.samples) {
        const uint64_t points = mlvm_graphics_path_count(plan.paths.at(command.path).get());
        const auto grid = plan.compute ? workgroups(plan.size) : Extent{1, 1};
        const uint64_t subrows = static_cast<uint64_t>(plan.size.height) * command.samples;
        plan.work += pixels * command.samples * command.samples;
        // Account for edge setup per workgroup and worst-case active edge
        // visits on each sampled row (replicated across horizontal tiles).
        plan.work += points * (grid.pixels() + subrows * grid.width);
    }
    if (plan.work > max_work)
        throw std::invalid_argument("draw commands exceed the reference execution budget");
    plan.commands.push_back(command);
}

Command command(Node node, bool fill)
{
    const auto color = static_cast<uint32_t>(
        bounded_int(get(node, "color"), 0, std::numeric_limits<uint32_t>::max(), "color"));
    if (!fill)
        return {color};
    const auto *rule = get(node, "rule");
    const auto name = rule ? text(rule) : "nonzero";
    if (name != "nonzero" && name != "evenodd")
        throw std::invalid_argument("fill rule must be nonzero or evenodd");
    const auto *samples = get(node, "samples");
    return {color, 0, name == "evenodd",
            samples ? static_cast<unsigned>(bounded_int(samples, 1, 8, "samples")) : 4};
}

bool compute_target(Node value)
{
    if (text(value) == "compute")
        return true;
    if (text(value) == "cpu")
        return false;
    throw std::invalid_argument("target must be cpu or compute");
}

Plan lower_scene(Node scene, bool compute)
{
    if (text(get(scene, "format")) != scene_format)
        throw std::invalid_argument("expected a mlvm.vector.v1 scene");
    Plan plan{extent(scene), compute, {}, {}};
    std::unordered_map<std::string_view, size_t> paths;
    size_t svg_remaining = max_svg_bytes;
    size_t index = 0;
    for (const auto *op : records(get(scene, "operations"), max_operations, "operations")) {
        try {
            const auto code = text(get(op, "op"));
            if (code == "vector.path") {
                const auto name = text(get(op, "result"));
                if (name.empty() || name.size() > 128 ||
                    !paths.emplace(name, plan.paths.size()).second)
                    throw std::invalid_argument("path result name is missing, too long, or already defined");
                const auto *source = get(op, "svg");
                if (!source || source->kind != MLVM_K_STRING)
                    throw std::invalid_argument("svg path data must be a string");
                const auto svg = text(source);
                if (svg.size() > svg_remaining)
                    throw std::invalid_argument("SVG path data exceeds the scene byte limit");
                svg_remaining -= svg.size();
                auto path = make_path();
                if (!mlvm_graphics_path_parse(path.get(), svg.data(), svg.size()))
                    throw std::invalid_argument("invalid SVG path data or path limit exceeded");
                add_path(plan, std::move(path));
            } else if (code == "vector.clear") {
                add_command(plan, command(op, false));
            } else if (code == "vector.fill") {
                const auto path = paths.find(text(get(op, "path")));
                if (path == paths.end())
                    throw std::invalid_argument("fill references an undefined path");
                auto fill = command(op, true);
                fill.path = path->second;
                add_command(plan, fill);
            } else {
                throw std::invalid_argument("unknown vector operation");
            }
        } catch (const std::invalid_argument &error) {
            throw std::invalid_argument("operation " + std::to_string(index) + ": " + error.what());
        }
        ++index;
    }
    return plan;
}

Value dimensions(Extent size)
{
    auto dims = array();
    push(dims.get(), integer(size.width));
    push(dims.get(), integer(size.height));
    return dims;
}

Value encode_plan(const Plan &plan)
{
    auto result = object();
    put(result.get(), "format", string(plan_format));
    put(result.get(), "target", string(plan.compute ? "compute" : "cpu"));
    put(result.get(), "width", integer(plan.size.width));
    put(result.get(), "height", integer(plan.size.height));
    put(result.get(), "pixel_format", string("argb8888"));
    if (plan.compute) {
        put(result.get(), "address_space", string("storage_image"));
        put(result.get(), "workgroup", dimensions({tile_size, tile_size}));
        put(result.get(), "grid", dimensions(workgroups(plan.size)));
    }
    auto paths = array();
    for (const auto &path : plan.paths) {
        auto points = array();
        for (size_t i = 0; i < mlvm_graphics_path_count(path.get()); ++i) {
            double x, y;
            int move;
            mlvm_graphics_path_point(path.get(), i, &x, &y, &move);
            auto point = array();
            push(point.get(), owned(mlvm_k_number(x)));
            push(point.get(), owned(mlvm_k_number(y)));
            push(point.get(), boolean(move != 0));
            push(points.get(), std::move(point));
        }
        push(paths.get(), std::move(points));
    }
    put(result.get(), "paths", std::move(paths));
    auto commands = array();
    for (const auto &cmd : plan.commands) {
        auto item = object();
        const auto kernel = cmd.samples ? "fill" : "clear";
        if (plan.compute) {
            put(item.get(), "op", string("compute.dispatch"));
            put(item.get(), "kernel", string(kernel));
        } else {
            put(item.get(), "op", string(std::string("raster.") + kernel));
        }
        put(item.get(), "color", integer(cmd.color));
        if (cmd.samples) {
            put(item.get(), "path", integer(cmd.path));
            put(item.get(), "rule", string(cmd.evenodd ? "evenodd" : "nonzero"));
            put(item.get(), "samples", integer(cmd.samples));
        }
        push(commands.get(), std::move(item));
    }
    put(result.get(), "commands", std::move(commands));
    return result;
}

bool dimensions_match(Node node, Extent expected)
{
    return node && node->kind == MLVM_K_ARRAY && node->as.array.len == 2 &&
           node->as.array.items[0]->kind == MLVM_K_INTEGER &&
           node->as.array.items[1]->kind == MLVM_K_INTEGER &&
           node->as.array.items[0]->as.integer == expected.width &&
           node->as.array.items[1]->as.integer == expected.height;
}

Plan decode_plan(Node node)
{
    if (text(get(node, "format")) != plan_format || text(get(node, "pixel_format")) != "argb8888")
        throw std::invalid_argument("expected a mlvm.graphics.plan.v1 ARGB8888 plan");
    Plan plan{extent(node), compute_target(get(node, "target")), {}, {}};
    if (plan.compute && (text(get(node, "address_space")) != "storage_image" ||
                         !dimensions_match(get(node, "workgroup"), {tile_size, tile_size}) ||
                         !dimensions_match(get(node, "grid"), workgroups(plan.size))))
        throw std::invalid_argument("invalid compute storage image or dispatch dimensions");

    for (const auto *resource : records(get(node, "paths"), max_operations, "paths")) {
        auto path = make_path();
        for (const auto *entry : records(resource, MLVM_GRAPHICS_MAX_POINTS, "path points")) {
            const auto point = records(entry, 3, "point");
            if (point.size() != 3 || point[2]->kind != MLVM_K_BOOL)
                throw std::invalid_argument("path points must be [x, y, move]");
            const auto move = point[2]->as.boolean;
            if ((!mlvm_graphics_path_count(path.get()) && !move) ||
                !mlvm_graphics_path_append(path.get(), coordinate(point[0]), coordinate(point[1]), move))
                throw std::invalid_argument("invalid flattened path point or path limit exceeded");
        }
        add_path(plan, std::move(path));
    }
    for (const auto *op : records(get(node, "commands"), max_operations, "commands")) {
        auto code = text(get(op, "op"));
        if (plan.compute) {
            if (code != "compute.dispatch")
                throw std::invalid_argument("compute plans require dispatch instructions");
            code = text(get(op, "kernel"));
        }
        const bool fill = code == (plan.compute ? "fill" : "raster.fill");
        if (!fill && code != (plan.compute ? "clear" : "raster.clear"))
            throw std::invalid_argument("unknown render command");
        if (fill && (!get(op, "samples") || !get(op, "rule")))
            throw std::invalid_argument("lowered fill requires an explicit sample count and rule");
        auto cmd = command(op, fill);
        if (fill)
            cmd.path = bounded_int(get(op, "path"), 0, static_cast<long long>(plan.paths.size()) - 1, "path");
        add_command(plan, cmd);
    }
    return plan;
}

void draw(const Plan &plan, const Command &cmd, uint32_t *pixels,
          int x, int y, int width, int height)
{
    if (cmd.samples) {
        if (!mlvm_graphics_fill(pixels, plan.size.width, plan.size.height, x, y, width, height,
                                plan.paths[cmd.path].get(), cmd.color, cmd.evenodd, cmd.samples))
            throw std::runtime_error("Millstone scanline fill failed");
    } else {
        for (int row = y; row < y + height; ++row)
            std::fill_n(pixels + static_cast<size_t>(row) * plan.size.width + x, width, cmd.color);
    }
}

void execute(const Plan &plan, uint32_t *pixels)
{
    // Completing all tiles of each dispatch preserves painter order between
    // dispatches. Partial edge tiles cover only in-bounds image pixels.
    for (const auto &cmd : plan.commands) {
        if (!plan.compute) {
            draw(plan, cmd, pixels, 0, 0, plan.size.width, plan.size.height);
            continue;
        }
        for (int y = 0; y < plan.size.height; y += tile_size)
            for (int x = 0; x < plan.size.width; x += tile_size)
                draw(plan, cmd, pixels, x, y, std::min(tile_size, plan.size.width - x),
                     std::min(tile_size, plan.size.height - y));
    }
}

Value dialects()
{
    auto value = object();
    const auto add = [&](std::string_view name, std::initializer_list<std::string_view> operations) {
        auto codes = array();
        for (const auto opcode : operations)
            push(codes.get(), string(opcode));
        put(value.get(), name, std::move(codes));
    };
    add("vector", {"vector.path", "vector.clear", "vector.fill"});
    add("raster", {"raster.clear", "raster.fill"});
    add("compute", {"compute.dispatch"});
    return value;
}

Value envelope(std::string_view operation, Value value, std::string_view error = {})
{
    auto result = object();
    auto diagnostics = array();
    if (!error.empty()) {
        auto diagnostic = object();
        put(diagnostic.get(), "severity", string("error"));
        put(diagnostic.get(), "message", string(error));
        push(diagnostics.get(), std::move(diagnostic));
        value = owned(mlvm_k_new(MLVM_K_NULL));
    }
    put(result.get(), "operation", string(operation));
    put(result.get(), "status", string(error.empty() ? "ok" : "error"));
    put(result.get(), "value", std::move(value));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

template<typename Run>
mlvm_k_value *guard(std::string_view operation, Run run)
{
    try {
        try {
            return run().release();
        } catch (const std::invalid_argument &error) {
            return envelope(operation, {}, error.what()).release();
        } catch (const std::runtime_error &error) {
            return envelope(operation, {}, error.what()).release();
        }
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

} // namespace

extern "C" mlvm_k_value *mlvm_graphics_run(const char *op, Node payload)
{
    const std::string_view operation = op ? op : "";
    return guard(operation, [&] {
        if (operation == "list_dialects")
            return envelope(operation, dialects());
        if (operation == "verify") {
            lower_scene(payload, false);
            return envelope(operation, boolean(true));
        }
        if (operation == "lower")
            return envelope(operation, encode_plan(lower_scene(get(payload, "scene"),
                                                               compute_target(get(payload, "target")))));
        throw std::invalid_argument("unknown graphics operation");
    });
}

extern "C" mlvm_k_value *mlvm_graphics_render(Node node, mlvm_graphics_image *image)
{
    return guard("render", [&] {
        if (!image || image->pixels || image->width || image->height)
            throw std::invalid_argument("render requires an empty output image");
        const auto plan = decode_plan(node);
        std::unique_ptr<uint32_t, decltype(&std::free)> pixels(
            static_cast<uint32_t *>(std::calloc(plan.size.pixels(), sizeof(uint32_t))), std::free);
        if (!pixels)
            throw std::bad_alloc();
        execute(plan, pixels.get());
        auto success = envelope("render", boolean(true));
        *image = {pixels.release(), plan.size.width, plan.size.height};
        return success;
    });
}

extern "C" void mlvm_graphics_image_free(mlvm_graphics_image *image)
{
    if (image) {
        std::free(image->pixels);
        *image = {};
    }
}
