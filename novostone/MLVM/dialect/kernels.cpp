#include "../ir/compiler_detail.hpp"
#include "../ir/compiler.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace mlvm::ilkern::detail {
namespace {

using Node = const mlvm_k_value *;
using Names = std::set<std::string>;

bool kind(Node value, mlvm_k_kind expected)
{
    return value && value->kind == expected;
}

Node first(std::initializer_list<Node> values)
{
    for (auto value : values)
        if (value)
            return value;
    return nullptr;
}

Value mapping(Node node)
{
    if (kind(node, MLVM_K_OBJECT))
        return clone(node);
    auto result = object();
    if (node && node->kind != MLVM_K_NULL)
        put(result.get(), "data", clone(node));
    return result;
}

template<typename Visit>
void fields(Node node, Visit visit)
{
    if (kind(node, MLVM_K_OBJECT))
        for (size_t i = 0; i < node->as.object.len; ++i)
            visit(node->as.object.keys[i], node->as.object.values[i]);
}

bool truth(Node node)
{
    if (!node)
        return false;
    switch (node->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_BOOL: return node->as.boolean;
    case MLVM_K_INTEGER: return node->as.integer != 0;
    case MLVM_K_NUMBER: return node->as.number != 0;
    case MLVM_K_STRING: return !text(node).empty();
    case MLVM_K_ARRAY: return node->as.array.len != 0;
    case MLVM_K_OBJECT: return node->as.object.len != 0;
    }
    return false;
}

std::string_view trim(std::string_view input)
{
    constexpr std::string_view whitespace = " \t\r\n\v\f";
    const auto begin = input.find_first_not_of(whitespace);
    if (begin == std::string_view::npos)
        return {};
    return input.substr(begin, input.find_last_not_of(whitespace) - begin + 1);
}

long long count(Node node, long long fallback = 0)
{
    if (!truth(node))
        return fallback;
    if (kind(node, MLVM_K_INTEGER))
        return node->as.integer;
    if (kind(node, MLVM_K_BOOL))
        return 1;
    if (kind(node, MLVM_K_NUMBER)) {
        const auto value = node->as.number;
        const auto bound = std::ldexp(1.0, std::numeric_limits<long long>::digits);
        if (value >= -bound && value < bound)
            return static_cast<long long>(value);
    }
    auto input = trim(text(node));
    if (input.starts_with('+')) {
        input.remove_prefix(1);
        if (input.starts_with('-'))
            throw std::invalid_argument("expected an integer");
    }
    if (!input.empty()) {
        long long result = 0;
        const auto end = input.data() + input.size();
        const auto parsed = std::from_chars(input.data(), end, result);
        if (parsed.ec == std::errc{} && parsed.ptr == end)
            return result;
    }
    throw std::invalid_argument("expected an integer");
}

long long checked_add(long long lhs, long long rhs)
{
    if ((rhs > 0 && lhs > std::numeric_limits<long long>::max() - rhs) ||
        (rhs < 0 && lhs < std::numeric_limits<long long>::min() - rhs))
        throw std::invalid_argument("integer result is out of range");
    return lhs + rhs;
}

// Used for directive initializers and textual scalar coercion.
void append_json(std::string &output, Node node)
{
    if (!node || node->kind == MLVM_K_NULL) {
        output += "null";
        return;
    }
    switch (node->kind) {
    case MLVM_K_BOOL:
        output += node->as.boolean ? "true" : "false";
        break;
    case MLVM_K_INTEGER:
        output += std::to_string(node->as.integer);
        break;
    case MLVM_K_NUMBER: {
        char buffer[64];
        const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), node->as.number);
        if (converted.ec != std::errc{} || !std::isfinite(node->as.number))
            throw std::invalid_argument("invalid JSON number");
        const std::string_view formatted(buffer, converted.ptr - buffer);
        output += formatted;
        if (formatted.find_first_of(".eE") == std::string_view::npos)
            output += ".0";
        break;
    }
    case MLVM_K_STRING:
        output += '"';
        for (const unsigned char ch : text(node)) {
            switch (ch) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (ch < 32) {
                    constexpr auto hex = "0123456789abcdef";
                    output += "\\u00";
                    output += hex[ch >> 4];
                    output += hex[ch & 15];
                } else {
                    output += static_cast<char>(ch);
                }
                break;
            }
        }
        output += '"';
        break;
    case MLVM_K_ARRAY: {
        output += '[';
        const char *separator = "";
        for (auto item : items(node)) {
            output += std::exchange(separator, ", ");
            append_json(output, item);
        }
        output += ']';
        break;
    }
    case MLVM_K_OBJECT: {
        output += '{';
        const char *separator = "";
        fields(node, [&](const char *key, Node value) {
            output += std::exchange(separator, ", ");
            append_json(output, string(key).get());
            output += ": ";
            append_json(output, value);
        });
        output += '}';
        break;
    }
    case MLVM_K_NULL:
        break;
    }
}

std::string str(Node node, std::string_view fallback = {})
{
    if (!node)
        return std::string(fallback);
    if (kind(node, MLVM_K_STRING))
        return std::string(text(node));
    if (kind(node, MLVM_K_NULL))
        return "None";
    if (kind(node, MLVM_K_BOOL))
        return node->as.boolean ? "True" : "False";
    std::string result;
    append_json(result, node);
    return result;
}

template<typename Range>
Value strings(const Range &values)
{
    auto result = array();
    for (const auto &value : values)
        push(result.get(), string(value));
    return result;
}

Value strings(std::initializer_list<std::string_view> values)
{
    return strings<std::initializer_list<std::string_view>>(values);
}

std::vector<std::string> string_list(Node values)
{
    std::vector<std::string> result;
    for (auto value : items(values))
        result.push_back(str(value));
    return result;
}

std::string join(const std::vector<std::string> &values, std::string_view separator)
{
    std::string result;
    std::string_view next;
    for (const auto &value : values) {
        result += std::exchange(next, separator);
        result += value;
    }
    return result;
}

Value diagnostic(std::string_view severity, std::string_view code, std::string_view message)
{
    auto result = object();
    put(result.get(), "severity", string(severity));
    put(result.get(), "code", string(code));
    put(result.get(), "message", string(message));
    return result;
}

template<typename Visit>
void instructions(Node input, Visit visit)
{
    for (auto function : items(get(input, "functions")))
        for (auto block : items(get(function, "blocks"))) {
            size_t index = 0;
            for (auto instruction : items(get(block, "instructions")))
                visit(function, block, index++, instruction);
        }
}

template<typename Rewrite>
Value rewrite_module(Node input, bool normalize, Rewrite rewrite)
{
    auto result = module(input);
    auto functions = array();
    for (auto raw_function : items(get(result.get(), "functions"))) {
        auto function = mapping(raw_function);
        auto blocks = array();
        for (auto raw_block : items(get(raw_function, "blocks"))) {
            auto block = mapping(raw_block);
            if (normalize) {
                if (!get(raw_block, "name"))
                    put(block.get(), "name", string("entry"));
                for (auto key : {"predecessors", "successors"})
                    if (!get(raw_block, key))
                        put(block.get(), key, array());
            }
            auto rewritten = array();
            for (auto raw_instruction : items(get(raw_block, "instructions"))) {
                auto instruction = mapping(raw_instruction);
                if (normalize) {
                    if (!get(raw_instruction, "op"))
                        put(instruction.get(), "op", string("nop"));
                    if (!get(raw_instruction, "operands"))
                        put(instruction.get(), "operands", array());
                    if (!get(raw_instruction, "result"))
                        put(instruction.get(), "result", string(""));
                }
                push(rewritten.get(), rewrite(std::move(instruction)));
            }
            put(block.get(), "instructions", std::move(rewritten));
            push(blocks.get(), std::move(block));
        }
        put(function.get(), "blocks", std::move(blocks));
        push(functions.get(), std::move(function));
    }
    put(result.get(), "functions", std::move(functions));
    return result;
}

std::string opcode(Node value)
{
    return str(first({get(value, "op"), get(value, "opcode")}), "nop");
}

// walk_instructions in the reference applies ensure_instruction before the
// caller sees the record, so a missing op defaults to nop.
std::string normalized_opcode(Node value)
{
    return str(get(value, "op"), "nop");
}

struct Request {
    Node input;
    Node payload;

    Node field(std::string_view key) const
    {
        return first({get(payload, key), get(input, key)});
    }

    long long number(std::string_view key, long long fallback) const
    {
        return count(field(key), fallback);
    }

    long long positive(std::string_view key, long long fallback) const
    {
        const auto size = number(key, fallback);
        if (size <= 0)
            throw std::invalid_argument(std::string(key) + " must be positive");
        return size;
    }

    long long capacity() const
    {
        for (auto source : {payload, input})
            for (auto key : {"heap_size", "capacity", "bytes"})
                if (auto size = get(source, key))
                    return std::max(1LL, count(size, 4096));
        return 4096;
    }
};

struct HeapObject {
    std::string id;
    long long size;
    std::string type;
    long long age;
    bool marked;
    std::vector<std::string> refs;
    bool pinned;
};

Value heap_object(const HeapObject &item)
{
    auto row = object();
    put(row.get(), "id", string(item.id));
    put(row.get(), "size", integer(item.size));
    put(row.get(), "type", string(item.type));
    put(row.get(), "age", integer(item.age));
    put(row.get(), "marked", boolean(item.marked));
    put(row.get(), "refs", strings(item.refs));
    put(row.get(), "pinned", boolean(item.pinned));
    return row;
}

std::vector<HeapObject> heap_objects(Request request)
{
    Node source = first({get(request.payload, "allocations"), get(request.payload, "objects"),
                         get(request.input, "objects"), get(request.input, "allocations"),
                         get(request.input, "requests"), request.input});
    std::vector<HeapObject> result;
    // A module providing no heap records supplies allocation instructions.
    if (source != request.input || !kind(source, MLVM_K_OBJECT) ||
        !get(source, "functions")) {
        for (auto item : items(source)) {
            const auto size = first({get(item, "size"), get(item, "bytes"), get(item, "payload_size")});
            result.push_back({
                str(first({get(item, "id"), get(item, "name")}), "obj" + std::to_string(result.size())),
                std::max(0LL, size ? count(size) : 8),
                str(first({get(item, "type"), get(item, "kind")}), "object"),
                count(get(item, "age")), truth(first({get(item, "marked"), get(item, "live")})),
                string_list(first({get(item, "refs"), get(item, "references")})),
                truth(get(item, "pinned")),
            });
        }
    }
    if (result.empty())
        instructions(request.input, [&](Node, Node, size_t, Node item) {
            const auto op = normalized_opcode(item);
            if (op == "alloc" || op == "new" || op == "malloc" || op == "box")
                result.push_back({
                    str(get(item, "result"), "obj" + std::to_string(result.size())),
                    count(first({get(item, "size"), get(item, "bytes")}), 8),
                    str(get(item, "type"), "object"),
                    count(get(item, "age")), truth(get(item, "live")),
                    string_list(get(item, "refs")), truth(get(item, "pinned")),
                });
        });
    return result;
}

Value runtime(std::string_view component, std::string_view header)
{
    namespace fs = std::filesystem;
    fs::path root;
    if (const char *home = std::getenv("DWHOME"); home && *home) {
        root = fs::path(home) / "domlibs/dommemtk";
    } else {
        constexpr auto vendored = "third_party/libglr/third_party/memtkx";
        root = fs::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / vendored;
        std::error_code error;
        if (!fs::exists(root / header, error)) {
            for (auto dir = fs::current_path(error); !dir.empty() && dir != dir.root_path();
                 dir = dir.parent_path()) {
                if (fs::exists(dir / vendored / header, error)) {
                    root = dir / vendored;
                    break;
                }
            }
        }
    }
    std::error_code error;
    auto result = object();
    put(result.get(), "dommemtk_root", string(root.string()));
    put(result.get(), "component", string(component));
    put(result.get(), "header", string(header));
    put(result.get(), "header_present", boolean(fs::exists(root / header, error)));
    auto ffi = object();
    constexpr size_t probe_size = 32;
    auto allocation = std::unique_ptr<void, decltype(&std::free)>(std::malloc(probe_size), &std::free);
    if (allocation)
        std::memset(allocation.get(), 0xa5, probe_size);
    put(ffi.get(), "backend", string("native"));
    put(ffi.get(), "available", boolean(static_cast<bool>(allocation)));
    put(ffi.get(), "allocated", integer(allocation ? probe_size : 0));
    put(ffi.get(), "pointer", string("released"));
    put(result.get(), "ffi", std::move(ffi));
    return result;
}

Value allocations(const std::vector<HeapObject> &objects, long long alignment)
{
    auto result = array();
    long long cursor = 0;
    for (const auto &item : objects) {
        const auto size = std::max(0LL, item.size);
        const auto remainder = size % alignment;
        const auto aligned = remainder ? checked_add(size, alignment - remainder) : size;
        auto row = heap_object(item);
        put(row.get(), "offset", integer(cursor));
        put(row.get(), "aligned_size", integer(aligned));
        cursor = checked_add(cursor, aligned);
        put(row.get(), "end", integer(cursor));
        push(result.get(), std::move(row));
    }
    return result;
}

Value allocation_kernel(std::string_view op, Request request)
{
    constexpr auto header = "include/dommemtk/space/bump_pointer.hpp";
    auto result = runtime("allocator", header);
    if (op == "probe_ffi") {
        put(get(result.get(), "ffi"), "requested", integer(request.number("size", 32)));
        return result;
    }
    auto response = object();
    put(response.get(), "runtime", std::move(result));
    if (op == "reset_bump") {
        put(response.get(), "cursor", integer(0));
        put(response.get(), "capacity", integer(request.capacity()));
        return response;
    }
    const auto alignment = request.positive("alignment", 8);
    auto plan = allocations(heap_objects(request), alignment);
    const auto rows = items(plan.get());
    const auto used = rows.empty() ? 0 : count(get(rows.back(), "end"));
    put(response.get(), "plan", std::move(plan));
    put(response.get(), "total_bytes", integer(used));
    put(response.get(), "alignment", integer(alignment));
    if (op == "plan_allocations")
        return response;
    const auto capacity = request.capacity();
    put(response.get(), "capacity", integer(capacity));
    put(response.get(), "fits", boolean(used <= capacity));
    put(response.get(), "remaining", integer(std::max(0LL, capacity - used)));
    if (op != "simulate_allocations") {
        const auto chunk_size = request.positive("chunk_size", 1024);
        auto chunks = array();
        for (auto item : rows) {
            auto row = object();
            put(row.get(), "object", clone(get(item, "id")));
            put(row.get(), "offset", clone(get(item, "offset")));
            put(row.get(), "end", clone(get(item, "end")));
            put(row.get(), "chunk", integer(count(get(item, "offset")) / chunk_size));
            push(chunks.get(), std::move(row));
        }
        put(response.get(), "chunks", std::move(chunks));
        put(response.get(), "chunk_size", integer(chunk_size));
    }
    return response;
}

Value interval(long long start, long long end)
{
    auto result = object();
    put(result.get(), "start", integer(start));
    put(result.get(), "end", integer(end));
    return result;
}

Value freelist(std::string_view op, Request request)
{
    using Range = std::pair<long long, long long>;
    std::vector<Range> ranges;
    for (auto item : items(request.field("free_ranges"))) {
        const auto start = count(first({get(item, "start"), get(item, "offset")}));
        const auto size = count(first({get(item, "size"), get(item, "bytes")}));
        if (size > 0)
            ranges.emplace_back(start, checked_add(start, size));
    }
    std::sort(ranges.begin(), ranges.end());
    std::vector<Range> merged;
    for (const auto &range : ranges) {
        if (!merged.empty() && range.first <= merged.back().second)
            merged.back().second = std::max(merged.back().second, range.second);
        else
            merged.push_back(range);
    }
    auto result = object();
    auto free = array();
    auto classes = object();
    for (auto key : {"small", "medium", "large"})
        put(classes.get(), key, array());
    auto chosen = clone(nullptr);
    const auto requested = op == "allocate_first_fit"
        ? count(first({get(request.payload, "size"), get(request.input, "request_size")})) : 0;
    long long total = 0;
    for (const auto &[start, end] : merged) {
        if (start < 0 && end > std::numeric_limits<long long>::max() + start)
            throw std::invalid_argument("free range is too large");
        const auto size = end - start;
        auto row = interval(start, end);
        put(row.get(), "size", integer(size));
        if (op == "coalesce_free_ranges")
            total = checked_add(total, size);
        else
            push(get(classes.get(), size <= 64 ? "small" : size <= 512 ? "medium" : "large"), clone(row.get()));
        if (op == "allocate_first_fit" && size >= requested && kind(chosen.get(), MLVM_K_NULL))
            chosen = clone(row.get());
        push(free.get(), std::move(row));
    }
    put(result.get(), "free_ranges", std::move(free));
    put(result.get(), "runtime", runtime("freelist", "include/dommemtk/space/free_list.hpp"));
    if (op == "coalesce_free_ranges")
        put(result.get(), "free_bytes", integer(total));
    else
        put(result.get(), "classes", std::move(classes));
    if (op == "allocate_first_fit") {
        put(result.get(), "request_size", integer(requested));
        put(result.get(), "satisfied", boolean(!kind(chosen.get(), MLVM_K_NULL)));
        put(result.get(), "allocation", std::move(chosen));
    }
    return result;
}

Value immix(std::string_view op, Request request)
{
    const auto block = request.positive("block_size", 32768);
    const auto line = request.positive("line_size", 128);
    const auto objects = heap_objects(request);
    const auto plan = allocations(objects, line);
    Names marked;
    for (const auto &item : objects)
        if (item.marked)
            marked.insert(item.id);
    auto result = object();
    auto placements = array();
    auto lines = array();
    auto recyclable = array();
    for (auto item : items(plan.get())) {
        const auto offset = count(get(item, "offset"));
        auto row = object();
        put(row.get(), "object", clone(get(item, "id")));
        put(row.get(), "block", integer(offset / block));
        put(row.get(), "line", integer(offset % block / line));
        put(row.get(), "size", clone(get(item, "aligned_size")));
        push(placements.get(), clone(row.get()));
        if (op != "layout_blocks") {
            const auto live = marked.contains(str(get(item, "id")));
            put(row.get(), "state", string(live ? "live" : "recyclable"));
            if (!live && op == "plan_recycle")
                push(recyclable.get(), clone(row.get()));
            push(lines.get(), std::move(row));
        }
    }
    put(result.get(), "block_size", integer(block));
    put(result.get(), "line_size", integer(line));
    put(result.get(), "placements", std::move(placements));
    put(result.get(), "runtime", runtime("immix", "include/dommemtk/space/immix_space.hpp"));
    if (op != "layout_blocks")
        put(result.get(), "lines", std::move(lines));
    if (op == "plan_recycle") {
        put(result.get(), "recyclable_count", integer(recyclable->as.array.len));
        put(result.get(), "recyclable_lines", std::move(recyclable));
    }
    return result;
}

Value large_objects(std::string_view op, Request request)
{
    const auto threshold = request.number("large_threshold", 8192);
    auto objects = heap_objects(request);
    const auto size = objects.size();
    std::erase_if(objects, [&](const auto &item) { return !item.pinned && item.size < threshold; });
    auto result = object();
    auto large = array();
    for (const auto &item : objects)
        push(large.get(), heap_object(item));
    put(result.get(), "threshold", integer(threshold));
    put(result.get(), "large_objects", std::move(large));
    put(result.get(), "small_count", integer(size - objects.size()));
    put(result.get(), "runtime", runtime("los", "include/dommemtk/space/los_space.hpp"));
    if (op != "classify_large_objects")
        put(result.get(), "plan", allocations(objects, 4096));
    if (op == "sweep_large_objects") {
        auto roots = string_list(request.field("roots"));
        if (roots.empty())
            for (const auto &item : objects)
                if (item.marked || item.pinned)
                    roots.push_back(item.id);
        const Names live(roots.begin(), roots.end());
        auto dead = array();
        long long bytes = 0;
        for (const auto &item : objects)
            if (!item.pinned && !live.contains(item.id)) {
                bytes = checked_add(bytes, item.size);
                push(dead.get(), heap_object(item));
            }
        put(result.get(), "live", strings(roots));
        put(result.get(), "reclaimable", std::move(dead));
        put(result.get(), "reclaimable_bytes", integer(bytes));
    }
    return result;
}

Value tracing(std::string_view op, Request request, bool copying)
{
    const auto objects = heap_objects(request);
    const auto roots = string_list(request.field("roots"));
    auto records = array();
    auto edges = array();
    std::map<std::string, const HeapObject *> graph;
    for (const auto &item : objects) {
        graph[item.id] = &item;
        push(records.get(), heap_object(item));
        for (const auto &ref : item.refs) {
            auto edge = object();
            put(edge.get(), "from", string(item.id));
            put(edge.get(), "to", string(ref));
            push(edges.get(), std::move(edge));
        }
    }
    auto result = object();
    put(result.get(), "objects", std::move(records));
    put(result.get(), "edges", std::move(edges));
    put(result.get(), "roots", strings(roots));
    put(result.get(), "runtime", copying
        ? runtime("semispace", "include/dommemtk/plan/semispace.hpp")
        : runtime("marksweep", "include/dommemtk/plan/marksweep.hpp"));
    if (op == "build_mark_graph")
        return result;
    auto work = roots;
    if (work.empty())
        for (const auto &item : objects)
            if (item.marked)
                work.push_back(item.id);
    Names live;
    while (!work.empty()) {
        auto id = std::move(work.back());
        work.pop_back();
        if (live.insert(id).second)
            if (const auto found = graph.find(id); found != graph.end())
                for (const auto &ref : found->second->refs)
                    if (!live.contains(ref))
                        work.push_back(ref);
    }
    put(result.get(), "reachable", strings(live));
    put(result.get(), "live_count", integer(live.size()));
    if (op == "plan_sweep") {
        auto dead = array();
        long long bytes = 0;
        for (const auto &item : objects)
            if (!item.pinned && !live.contains(item.id)) {
                bytes = checked_add(bytes, item.size);
                push(dead.get(), heap_object(item));
            }
        put(result.get(), "dead", std::move(dead));
        put(result.get(), "reclaimable_bytes", integer(bytes));
    }
    if (copying) {
        auto movable = objects;
        std::erase_if(movable, [&](const auto &item) { return item.pinned || !live.contains(item.id); });
        auto plan = allocations(movable, 8);
        if (op != "plan_copying_collection") {
            auto forwarding = object();
            for (auto item : items(plan.get()))
                put(forwarding.get(), text(get(item, "id")), clone(get(item, "offset")));
            put(result.get(), "forwarding", std::move(forwarding));
        }
        put(result.get(), "to_space", std::move(plan));
        if (op == "flip_spaces") {
            put(result.get(), "from_space", string("old_to_space"));
            put(result.get(), "active_space", string("to_space"));
        }
    }
    return result;
}

Value generations(std::string_view op, Request request)
{
    const auto age = request.number("promotion_age", 2);
    const auto roots = string_list(request.field("roots"));
    const Names live(roots.begin(), roots.end());
    auto young = array();
    auto old = array();
    auto survivors = array();
    auto promoted = array();
    for (const auto &item : heap_objects(request)) {
        if (item.pinned || item.age >= age) {
            push(old.get(), heap_object(item));
            continue;
        }
        auto row = heap_object(item);
        if (op != "classify_generations" && (item.marked || live.contains(item.id))) {
            push(survivors.get(), clone(row.get()));
            if (op == "promote_survivors" && item.age + 1 >= age) {
                auto updated = clone(row.get());
                put(updated.get(), "age", integer(item.age + 1));
                push(promoted.get(), std::move(updated));
            }
        }
        push(young.get(), std::move(row));
    }
    auto result = object();
    put(result.get(), "promotion_age", integer(age));
    put(result.get(), "young", std::move(young));
    put(result.get(), "old", std::move(old));
    put(result.get(), "runtime", runtime("generational", "include/dommemtk/plan/generational.hpp"));
    if (op != "classify_generations") {
        put(result.get(), "live_young", std::move(survivors));
        put(result.get(), "remembered_set", strings(string_list(request.field("remembered_set"))));
    }
    if (op == "promote_survivors")
        put(result.get(), "promoted", std::move(promoted));
    return result;
}

Value barriers(std::string_view op, Request request)
{
    auto result = object();
    auto records = array();
    auto lowered = array();
    for (auto item : items(request.field("mutations"))) {
        auto row = object();
        put(row.get(), "source", string(str(first({get(item, "source"), get(item, "object")}))));
        put(row.get(), "target", string(str(first({get(item, "target"), get(item, "value")}))));
        put(row.get(), "field", string(str(get(item, "field"))));
        push(records.get(), clone(row.get()));
        if (op != "record_mutations") {
            put(row.get(), "op", string("dommemtk.write_barrier"));
            push(lowered.get(), std::move(row));
        }
    }
    put(result.get(), "count", integer(records->as.array.len));
    put(result.get(), "mutations", std::move(records));
    put(result.get(), "runtime", runtime("barrier", "include/dommemtk/barrier/barrier.hpp"));
    if (op == "summarize_barrier_cost")
        put(result.get(), "estimated_cycles", integer(lowered->as.array.len * 6));
    if (op != "record_mutations")
        put(result.get(), "barriers", std::move(lowered));
    return result;
}

Value card_table(std::string_view op, Request request)
{
    const auto capacity = request.capacity();
    const auto size = request.positive("card_size", 512);
    std::set<long long> dirty;
    if (op != "build_card_table")
        for (auto item : items(request.field("dirty_offsets"))) {
            const auto offset = count(item);
            if (offset >= 0 && offset < capacity)
                dirty.insert(offset / size);
        }
    auto result = object();
    auto cards = array();
    auto dirty_cards = array();
    auto scan = array();
    for (long long start = 0, index = 0; start < capacity; ++index) {
        const auto end = start + std::min(capacity - start, size);
        auto card = interval(start, end);
        const auto is_dirty = dirty.contains(index);
        put(card.get(), "index", integer(index));
        put(card.get(), "dirty", boolean(is_dirty));
        if (is_dirty) {
            push(dirty_cards.get(), clone(card.get()));
            if (op == "scan_cards")
                push(scan.get(), interval(start, end));
        }
        push(cards.get(), std::move(card));
        start = end;
    }
    put(result.get(), "cards", std::move(cards));
    put(result.get(), "card_size", integer(size));
    put(result.get(), "runtime", runtime("card_table", "include/dommemtk/barrier/card_table.hpp"));
    if (op != "build_card_table")
        put(result.get(), "dirty", std::move(dirty_cards));
    if (op == "scan_cards")
        put(result.get(), "scan_ranges", std::move(scan));
    return result;
}

Value satb(std::string_view op, Request request)
{
    auto result = object();
    put(result.get(), "runtime", runtime("satb", "include/dommemtk/barrier/satb.hpp"));
    if (op == "snapshot_roots") {
        put(result.get(), "snapshot", strings(string_list(request.field("roots"))));
    } else {
        const auto values = string_list(request.field("old_values"));
        put(result.get(), "count", integer(values.size()));
        if (op == "drain_satb_buffer") {
            put(result.get(), "drained", strings(Names(values.begin(), values.end())));
            put(result.get(), "buffer", array());
        } else {
            put(result.get(), "buffer", strings(values));
        }
    }
    return result;
}

Value scheduler(std::string_view op, Request request)
{
    struct Packet {
        std::string id;
        std::string task;
        long long cost;
    };
    std::vector<Packet> packets;
    for (auto item : items(request.field("tasks"))) {
        const auto index = std::to_string(packets.size());
        packets.push_back({"packet" + index, str(first({get(item, "name"), get(item, "task")}),
                                                  "task" + index), count(get(item, "cost"), 1)});
    }
    if (packets.empty())
        packets = {{"packet0", "mark", 1}, {"packet1", "sweep", 1}, {"packet2", "compact", 1}};
    const bool schedule = op != "build_work_packets";
    const auto workers = schedule ? std::max(1LL, request.number("workers", 1)) : 1;
    if (schedule)
        std::sort(packets.begin(), packets.end(), [](const auto &lhs, const auto &rhs) {
            return lhs.cost == rhs.cost ? lhs.id < rhs.id : lhs.cost > rhs.cost;
        });
    auto result = object();
    auto rows = array();
    long long total = 0;
    for (const auto &packet : packets) {
        auto row = object();
        put(row.get(), "id", string(packet.id));
        put(row.get(), "task", string(packet.task));
        put(row.get(), "cost", integer(packet.cost));
        if (schedule)
            put(row.get(), "worker", integer(rows->as.array.len % static_cast<unsigned long long>(workers)));
        if (op == "summarize_pipeline")
            total = checked_add(total, packet.cost);
        push(rows.get(), std::move(row));
    }
    put(result.get(), schedule ? "schedule" : "packets", std::move(rows));
    put(result.get(), "runtime", runtime("scheduler", "include/dommemtk/scheduler/task_pipeline.hpp"));
    if (schedule)
        put(result.get(), "workers", integer(workers));
    if (op == "summarize_pipeline") {
        put(result.get(), "total_cost", integer(total));
        put(result.get(), "packet_count", integer(packets.size()));
    }
    return result;
}

Value operations(Node dialect)
{
    const auto source = get(dialect, "operations");
    auto result = object();
    if (kind(source, MLVM_K_OBJECT)) {
        fields(source, [&](const char *name, Node spec) { put(result.get(), name, mapping(spec)); });
    } else {
        for (auto spec : items(source)) {
            auto name = str(first({get(spec, "name"), get(spec, "op")}));
            if (!name.empty())
                put(result.get(), name, mapping(spec));
        }
    }
    return result;
}

Names keys(Node table)
{
    Names result;
    fields(table, [&](const char *key, Node) { result.insert(key); });
    return result;
}

Value core_dialect(std::string_view operation, Node dialect, Node spec = nullptr)
{
    auto payload = object();
    put(payload.get(), "data", clone(dialect));
    if (spec)
        put(payload.get(), "operation", clone(spec));
    auto value = core("ilkern.core.il_dialect", operation, payload.get(), nullptr);
    if (!value)
        throw std::logic_error("missing core dialect operation");
    auto envelope = object();
    put(envelope.get(), "operation", string(operation));
    put(envelope.get(), "status", string("ok"));
    put(envelope.get(), "diagnostics", array());
    put(envelope.get(), "value", std::move(value));
    return envelope;
}

Value dialect_composition(std::string_view op, Request request)
{
    struct DialectSpec {
        std::string name;
        Value operations;
    };
    std::vector<DialectSpec> dialect_list;
    auto raw = get(request.input, "dialects");
    if (!kind(raw, MLVM_K_ARRAY))
        raw = get(request.payload, "dialects");
    if (!kind(raw, MLVM_K_ARRAY))
        raw = kind(get(request.input, "dialect"), MLVM_K_OBJECT) ? get(request.input, "dialect") : nullptr;
    for (auto dialect : items(raw))
        dialect_list.push_back({str(get(dialect, "name"), "custom"), operations(dialect)});
    if (op == "compose_dialects" && dialect_list.empty())
        throw std::invalid_argument("compose_dialects requires a 'dialects' list");
    if (op == "merge_operations" && dialect_list.size() < 2)
        throw std::invalid_argument("merge_operations requires at least two dialects");

    auto all = object();
    std::map<std::string, Names> owners;
    std::map<std::string, size_t> occurrences;
    std::vector<std::string> sources;
    for (const auto &dialect : dialect_list) {
        sources.push_back(dialect.name);
        fields(dialect.operations.get(), [&](const char *name, Node spec) {
            owners[name].insert(dialect.name);
            ++occurrences[name];
            put(all.get(), name, clone(spec));
        });
    }
    auto conflicts = array();
    fields(all.get(), [&](const char *name, Node spec) {
        if (owners.at(name).size() > 1) {
            auto row = object();
            put(row.get(), "operation", string(name));
            put(row.get(), "dialects", strings(owners.at(name)));
            put(row.get(), "spec", clone(spec));
            push(conflicts.get(), std::move(row));
        }
    });
    auto result = object();
    if (op == "merge_operations") {
        put(result.get(), "total", integer(all->as.object.len));
        put(result.get(), "operations", std::move(all));
        put(result.get(), "conflicts", std::move(conflicts));
        return result;
    }

    auto resolved = object();
    auto renames = object();
    const auto strategy = str(get(request.payload, "strategy"), "qualify");
    for (const auto &dialect : dialect_list)
        fields(dialect.operations.get(), [&](const char *name, Node spec) {
            const auto qualified = dialect.name + "." + name;
            const bool conflicting = owners.at(name).size() > 1;
            if (op == "compose_dialects") {
                put(resolved.get(), qualified, clone(spec));
                if (occurrences.at(name) == 1 && !get(resolved.get(), name))
                    put(resolved.get(), name, clone(spec));
            } else if (conflicting && strategy == "qualify") {
                put(resolved.get(), qualified, clone(spec));
                put(renames.get(), dialect.name + "::" + name, string(qualified));
            } else if (strategy != "prefer_first" || !conflicting || !get(resolved.get(), name)) {
                put(resolved.get(), name, clone(spec));
            }
        });
    if (op == "compose_dialects") {
        auto composed = object();
        put(composed.get(), "name", string(join(sources, "+")));
        put(composed.get(), "sources", strings(sources));
        put(composed.get(), "operations", std::move(resolved));
        put(result.get(), "core_dialect", core_dialect("define_dialect", composed.get()));
        put(result.get(), "dialect", std::move(composed));
        put(result.get(), "conflicts", std::move(conflicts));
    } else {
        put(result.get(), "operations", std::move(resolved));
        put(result.get(), "renames", std::move(renames));
        put(result.get(), "strategy", string(strategy));
        put(result.get(), "conflicts_resolved", integer(conflicts->as.array.len));
    }
    return result;
}

Value declared_conversion(Request request)
{
    auto spec = get(request.input, "conversion");
    if (!kind(spec, MLVM_K_OBJECT))
        spec = get(request.payload, "conversion");
    if (!kind(spec, MLVM_K_OBJECT))
        spec = request.input;
    const auto source = str(first({get(spec, "source_dialect"), get(spec, "source")}));
    const auto target = str(first({get(spec, "target_dialect"), get(spec, "target")}));
    if (source.empty() || target.empty())
        throw std::invalid_argument("declare_conversion requires source_dialect and target_dialect");
    auto result = object();
    auto op_map = object();
    auto type_map = object();
    fields(first({get(spec, "op_map"), get(spec, "operations")}),
           [&](const char *key, Node value) { put(op_map.get(), key, mapping(value)); });
    fields(first({get(spec, "type_map"), get(spec, "types")}),
           [&](const char *key, Node value) { put(type_map.get(), key, string(str(value))); });
    put(result.get(), "source", string(source));
    put(result.get(), "target", string(target));
    put(result.get(), "op_map", std::move(op_map));
    put(result.get(), "type_map", std::move(type_map));
    put(result.get(), "illegal", strings(string_list(get(spec, "illegal"))));
    return result;
}

bool remap_type(mlvm_k_value *instruction, const char *key, Node types)
{
    if (auto existing = get(instruction, key))
        if (auto remapped = get(types, str(existing))) {
            put(instruction, key, string(str(remapped)));
            return true;
        }
    return false;
}

Value dialect_conversion(std::string_view op, Request request)
{
    auto conversion = declared_conversion(request);
    auto result = object();
    if (op == "declare_conversion") {
        put(result.get(), "conversion", std::move(conversion));
        return result;
    }
    const auto illegal_list = string_list(get(conversion.get(), "illegal"));
    const Names illegal(illegal_list.begin(), illegal_list.end());
    const auto types = get(conversion.get(), "type_map");
    const auto ops = get(conversion.get(), "op_map");
    if (op == "check_legality") {
        auto report = array();
        long long illegal_count = 0;
        instructions(request.input, [&](Node, Node, size_t, Node instruction) {
            const auto name = normalized_opcode(instruction);
            const bool rejected = illegal.contains(name);
            auto row = object();
            put(row.get(), "op", string(name));
            put(row.get(), "status", string(rejected ? "illegal" : get(ops, name) ? "converted" : "passthrough"));
            push(report.get(), std::move(row));
            illegal_count += rejected;
        });
        put(result.get(), "legality", std::move(report));
        put(result.get(), "illegal_count", integer(illegal_count));
        return result;
    }
    auto diagnostics = array();
    long long changed = 0;
    const auto source = str(get(conversion.get(), "source"));
    const auto target = str(get(conversion.get(), "target"));
    const bool types_only = op == "convert_types";
    if (types_only && !truth(types))
        throw std::invalid_argument("convert_types requires a non-empty type_map");
    auto converted = rewrite_module(request.input, true, [&](Value instruction) {
        if (types_only) {
            changed += remap_type(instruction.get(), "type", types);
            changed += remap_type(instruction.get(), "result_type", types);
        } else if (str(get(instruction.get(), "dialect"), source) == source) {
            const auto name = opcode(instruction.get());
            if (illegal.contains(name)) {
                push(diagnostics.get(), diagnostic("error", "illegal-op",
                     "operation '" + name + "' is illegal in the " + target + " dialect"));
            } else {
                if (auto spec = get(ops, name))
                    put(instruction.get(), "op", string(str(first({get(spec, "op"), get(spec, "to")}), name)));
                ++changed;
            }
            put(instruction.get(), "dialect", string(target));
            remap_type(instruction.get(), "type", types);
        }
        return instruction;
    });
    put(result.get(), "module", std::move(converted));
    if (types_only) {
        put(result.get(), "mapped_types", integer(changed));
    } else {
        auto dialect = object();
        put(dialect.get(), "name", string(target));
        put(result.get(), "converted", integer(changed));
        put(result.get(), "diagnostics", std::move(diagnostics));
        put(result.get(), "core_dialect", core_dialect("describe_dialect", dialect.get()));
        put(result.get(), "conversion", std::move(conversion));
    }
    return result;
}

Value langsys_version(std::string_view operation, Value input)
{
    auto payload = object();
    put(payload.get(), "data", std::move(input));
    auto options = object();
    put(options.get(), "operation", string(operation));
    const auto envelope = owned(mlvm_ilkern_run("langsys.interop.version_handshake",
                                              payload.get(), options.get()));
    return clone(get(envelope.get(), "result"));
}

Value dialect_evolution(std::string_view op, Request request)
{
    auto result = object();
    const auto nested = get(request.input, "dialect");
    const auto dialect = kind(nested, MLVM_K_OBJECT) ? nested : request.input;
    if (op == "version_dialect") {
        const auto version = str(first({get(request.payload, "version"), get(dialect, "version")}), "1.0.0");
        auto stamped = mapping(dialect);
        auto changelog = array();
        for (auto item : items(get(request.payload, "changelog"))) {
            auto row = object();
            put(row.get(), "kind", string(str(get(item, "kind"), "change")));
            put(row.get(), "detail", string(str(get(item, "detail"))));
            push(changelog.get(), std::move(row));
        }
        put(stamped.get(), "name", string(str(get(dialect, "name"), "custom")));
        put(stamped.get(), "version", string(version));
        put(stamped.get(), "changelog", std::move(changelog));
        put(result.get(), "dialect", std::move(stamped));
        auto input = object();
        put(input.get(), "version", string(version));
        put(result.get(), "langsys", langsys_version("advertise_features", std::move(input)));
        return result;
    }
    if (op == "deprecate_operations") {
        const auto deprecated_list = string_list(get(request.payload, "deprecated"));
        const Names deprecated(deprecated_list.begin(), deprecated_list.end());
        Names used;
        instructions(request.input, [&](Node, Node, size_t, Node node) {
            const auto name = normalized_opcode(node);
            if (deprecated.contains(name))
                used.insert(name);
        });
        auto table = object();
        fields(get(dialect, "operations"), [&](const char *key, Node spec) {
            auto updated = mapping(spec);
            if (deprecated.contains(key))
                put(updated.get(), "deprecated", boolean(true));
            put(table.get(), key, std::move(updated));
        });
        auto stamped = mapping(dialect);
        put(stamped.get(), "operations", std::move(table));
        put(result.get(), "dialect", std::move(stamped));
        put(result.get(), "deprecated", strings(deprecated));
        put(result.get(), "used_deprecated", strings(used));
        return result;
    }
    const auto nested_migration = get(request.payload, "migration");
    const auto migration = kind(nested_migration, MLVM_K_OBJECT) ? nested_migration : request.payload;
    const auto renames = get(migration, "renames");
    const auto removals = string_list(get(migration, "removed"));
    const Names removed(removals.begin(), removals.end());
    const auto target = str(first({get(migration, "target_version"), get(migration, "version")}), "2.0.0");
    const auto type_renames = op == "migrate_dialect" ? get(migration, "type_renames") : nullptr;
    auto diagnostics = array();
    long long renamed = 0;
    long long mapped = 0;
    auto upgraded = rewrite_module(request.input, false, [&](Value instruction) {
        const auto name = opcode(instruction.get());
        if (removed.contains(name)) {
            push(diagnostics.get(), diagnostic("error", "removed-op",
                 "operation '" + name + "' was removed in dialect " + target));
        } else if (const auto replacement = get(renames, name)) {
            put(instruction.get(), "op", string(str(replacement)));
            ++renamed;
        }
        mapped += remap_type(instruction.get(), "type", type_renames);
        mapped += remap_type(instruction.get(), "result_type", type_renames);
        return instruction;
    });
    put(upgraded.get(), "dialect_version", string(target));
    put(result.get(), "module", std::move(upgraded));
    put(result.get(), "renamed", integer(renamed));
    put(result.get(), "diagnostics", std::move(diagnostics));
    if (truth(type_renames))
        put(result.get(), "mapped_types", integer(mapped));
    auto input = object();
    if (op == "migrate_dialect") {
        put(input.get(), "version", string(str(get(migration, "target_version"), "2.0.0")));
        put(result.get(), "langsys", langsys_version("negotiate_version", std::move(input)));
    } else {
        put(input.get(), "requested", string(target));
        put(input.get(), "provided", string(str(get(request.input, "dialect_version"), "1.0.0")));
        put(result.get(), "langsys", langsys_version("check_compatibility", std::move(input)));
    }
    return result;
}

Value registered_operations(Node input)
{
    auto sources = object();
    for (auto dialect : items(get(input, "dialects")))
        put(sources.get(), str(get(dialect, "name"), "custom"), mapping(dialect));
    auto registry = object();
    const auto add = [&](std::string_view owner, Node dialect) {
        const auto table = operations(dialect);
        fields(table.get(), [&](const char *key, Node spec) {
            put(registry.get(), std::string(owner) + "." + key, clone(spec));
            if (!get(registry.get(), key))
                put(registry.get(), key, clone(spec));
        });
    };
    fields(sources.get(), add);
    const auto inline_dialect = get(input, "dialect");
    if (truth(get(inline_dialect, "name")))
        add(str(get(inline_dialect, "name")), inline_dialect);
    return registry;
}

Value verify_dialect(std::string_view op, Node input)
{
    const auto dialect = first({get(input, "dialect"), input});
    auto result = object();
    auto diagnostics = array();
    bool valid = true;
    if (op == "verify_dialect") {
        const auto name = str(get(dialect, "name"));
        if (name.empty()) {
            valid = false;
            push(diagnostics.get(), diagnostic("error", "missing-name", "dialect requires a name"));
        }
        const auto table = operations(dialect);
        const Names traits{"pure", "terminator", "memory", "side_effect", "commutative",
                           "associative", "idempotent", "has_result", "variadic"};
        fields(table.get(), [&](const char *key, Node spec) {
            const auto arity = get(spec, "operands");
            const auto prefix = std::string("operation ") + key + ": ";
            if (arity && !kind(arity, MLVM_K_INTEGER) && !kind(arity, MLVM_K_BOOL)) {
                valid = false;
                push(diagnostics.get(), diagnostic("error", "bad-arity", prefix + "operands must be an integer"));
            }
            for (const auto &trait : string_list(get(spec, "traits")))
                if (!traits.contains(trait))
                    push(diagnostics.get(), diagnostic("warning", "unknown-trait",
                         prefix + "unknown trait '" + trait + "'"));
        });
        auto described = object();
        put(described.get(), "name", string(name));
        put(described.get(), "operations", clone(table.get()));
        put(result.get(), "valid", boolean(valid));
        put(result.get(), "dialect", string(name));
        put(result.get(), "operations", strings(keys(table.get())));
        put(result.get(), "diagnostics", std::move(diagnostics));
        put(result.get(), "core_dialect", core_dialect("describe_dialect", described.get()));
        return result;
    }
    const auto registry = registered_operations(input);
    const bool arities = op == "check_operand_arities";
    Names used;
    instructions(input, [&](Node, Node, size_t, Node instruction) {
        const auto name = normalized_opcode(instruction);
        used.insert(name);
        const auto spec = get(registry.get(), name);
        if (arities) {
            const auto declared = get(spec, "operands");
            const auto traits = string_list(get(spec, "traits"));
            const auto received = static_cast<long long>(items(get(instruction, "operands")).size());
            if ((kind(declared, MLVM_K_INTEGER) || kind(declared, MLVM_K_BOOL)) &&
                std::find(traits.begin(), traits.end(), "variadic") == traits.end() &&
                count(declared) != received)
                push(diagnostics.get(), diagnostic("error", "arity-mismatch",
                     "operation '" + name + "' expects " + std::to_string(count(declared)) +
                     " operands but received " + std::to_string(received)));
        } else if (!spec) {
            push(diagnostics.get(), diagnostic("error", "unregistered-op",
                 "operation '" + name + "' is not registered in any module dialect"));
        }
    });
    if (op == "lint_dialect") {
        auto warnings = array();
        const auto table = operations(dialect);
        fields(table.get(), [&](const char *key, Node spec) {
            if (!truth(get(spec, "summary")))
                push(warnings.get(), diagnostic("warning", "missing-summary",
                     std::string("operation ") + key + " lacks a summary"));
        });
        put(result.get(), "errors", std::move(diagnostics));
        put(result.get(), "warnings", std::move(warnings));
    } else {
        put(result.get(), "valid", boolean(!truth(diagnostics.get())));
        put(result.get(), "diagnostics", std::move(diagnostics));
    }
    if (!arities) {
        auto unused = keys(registry.get());
        for (const auto &name : used)
            unused.erase(name);
        put(result.get(), "unused_operations", strings(unused));
    }
    if (op == "check_operation_invariants")
        put(result.get(), "used_operations", strings(used));
    return result;
}

Value export_dialects(Node input)
{
    auto table = object();
    Names known;
    for (auto dialect : items(get(input, "dialects"))) {
        const auto specs = operations(dialect);
        const auto names = keys(specs.get());
        known.insert(names.begin(), names.end());
        put(table.get(), str(get(dialect, "name"), "custom"), strings(names));
    }
    Names used;
    Names unresolved;
    instructions(input, [&](Node, Node, size_t, Node instruction) {
        const auto name = normalized_opcode(instruction);
        used.insert(name);
        if (!known.contains(name))
            unresolved.insert(name);
    });
    auto bundle = object();
    put(bundle.get(), "dialects", std::move(table));
    put(bundle.get(), "used_operations", strings(used));
    auto result = object();
    put(result.get(), "bundle", std::move(bundle));
    put(result.get(), "unresolved_references", strings(unresolved));
    return result;
}

bool equal(Node lhs, Node rhs)
{
    if (!lhs || !rhs)
        return lhs == rhs;
    if (lhs->kind == MLVM_K_OBJECT && rhs->kind == MLVM_K_OBJECT) {
        if (lhs->as.object.len != rhs->as.object.len)
            return false;
        bool matches = true;
        fields(lhs, [&](const char *key, Node value) {
            if (matches)
                matches = equal(value, get(rhs, key));
        });
        return matches;
    }
    if (lhs->kind == MLVM_K_ARRAY && rhs->kind == MLVM_K_ARRAY) {
        if (lhs->as.array.len != rhs->as.array.len)
            return false;
        for (size_t i = 0; i < lhs->as.array.len; ++i)
            if (!equal(lhs->as.array.items[i], rhs->as.array.items[i]))
                return false;
        return true;
    }
    const auto numeric = [](Node value) {
        return value->kind == MLVM_K_BOOL || value->kind == MLVM_K_INTEGER || value->kind == MLVM_K_NUMBER;
    };
    if (numeric(lhs) && numeric(rhs)) {
        const auto number = [](Node value) -> long double {
            if (value->kind == MLVM_K_NUMBER)
                return value->as.number;
            return value->kind == MLVM_K_BOOL ? value->as.boolean : value->as.integer;
        };
        return number(lhs) == number(rhs);
    }
    if (lhs->kind != rhs->kind)
        return false;
    if (lhs->kind == MLVM_K_NULL)
        return true;
    return lhs->kind == MLVM_K_STRING && text(lhs) == text(rhs);
}

bool match(Node pattern, Node value, mlvm_k_value *bindings)
{
    const auto name = text(pattern);
    if (name.starts_with('?')) {
        if (const auto bound = get(bindings, name))
            return equal(bound, value);
        put(bindings, name, clone(value));
        return true;
    }
    if (kind(pattern, MLVM_K_OBJECT)) {
        if (!kind(value, MLVM_K_OBJECT))
            return false;
        bool matches = true;
        fields(pattern, [&](const char *key, Node requirement) {
            if (matches) {
                const auto field = get(value, key);
                matches = field && match(requirement, field, bindings);
            }
        });
        return matches;
    }
    if (kind(pattern, MLVM_K_ARRAY)) {
        if (!kind(value, MLVM_K_ARRAY) || pattern->as.array.len != value->as.array.len)
            return false;
        for (size_t i = 0; i < pattern->as.array.len; ++i)
            if (!match(pattern->as.array.items[i], value->as.array.items[i], bindings))
                return false;
        return true;
    }
    return equal(pattern, value);
}

Value instantiate(Node pattern, Node bindings)
{
    const auto name = text(pattern);
    if (name.starts_with('?') && get(bindings, name))
        return clone(get(bindings, name));
    if (kind(pattern, MLVM_K_OBJECT)) {
        auto result = object();
        fields(pattern, [&](const char *key, Node value) {
            put(result.get(), key, instantiate(value, bindings));
        });
        return result;
    }
    if (kind(pattern, MLVM_K_ARRAY)) {
        auto result = array();
        for (auto item : items(pattern))
            push(result.get(), instantiate(item, bindings));
        return result;
    }
    return clone(pattern);
}

Value saturate_patterns(Request request, Node options, const std::vector<Node>& rules)
{
    const auto limit_arg = first({get(options, "max_iterations"), request.field("max_iterations")});
    const auto limit = limit_arg ? count(limit_arg, 0) : 64;
    if ((limit_arg && !kind(limit_arg, MLVM_K_INTEGER)) || limit < 1 || limit > 256)
        throw std::invalid_argument("max_iterations must be an integer from 1 to 256");
    const auto order_arg = first({get(options, "order"), request.field("order")});
    const auto order = order_arg ? text(order_arg) : "post";
    if (order != "pre" && order != "post")
        throw std::invalid_argument("rewrite order must be 'pre' or 'post'");
    for (auto rule : rules)
        if (!kind(get(rule, "source"), MLVM_K_OBJECT) || !kind(get(rule, "target"), MLVM_K_OBJECT) ||
            !get(rule, "source")->as.object.len)
            throw std::invalid_argument("saturation rules require a nonempty source and an object target");

    auto applications = array();
    auto current = module(first({get(request.input, "module"), request.input}));
    auto result = object();
    long long iterations = 0;
    bool stable = false;
    for (; iterations < limit && !stable; ++iterations) {
        const auto start = applications->as.array.len;
        size_t visited = 0;
        const auto rewrite = [&](auto &&self, Node node, unsigned depth) -> Value {
            if (depth > 64 || ++visited > 100000)
                throw std::invalid_argument("rewrite instruction tree exceeds the supported resource limit");
            auto apply = [&](Value &value) {
                if (!kind(value.get(), MLVM_K_OBJECT))
                    return;
                for (size_t i = 0; i < rules.size(); ++i) {
                    const auto rule = rules[i];
                    auto bindings = object();
                    if (!match(get(rule, "source"), value.get(), bindings.get()))
                        continue;
                    auto next = instantiate(get(rule, "target"), bindings.get());
                    if (const auto location = get(value.get(), "location");
                        location && !get(next.get(), "location"))
                        put(next.get(), "location", clone(location));
                    if (equal(value.get(), next.get()))
                        continue;
                    if (applications->as.array.len >= 10000)
                        throw std::invalid_argument("saturation exceeded 10000 rewrite applications");
                    push(applications.get(), string(str(get(rule, "name"), "rule_" + std::to_string(i))));
                    value = std::move(next);
                    break;
                }
            };
            auto value = clone(node);
            if (order == "pre")
                apply(value);
            if (kind(value.get(), MLVM_K_OBJECT)) {
                auto children = object();
                fields(value.get(), [&](const char *key, Node child) {
                    put(children.get(), key, self(self, child, depth + 1));
                });
                value = std::move(children);
            } else if (kind(value.get(), MLVM_K_ARRAY)) {
                auto children = array();
                for (auto child : items(value.get()))
                    push(children.get(), self(self, child, depth + 1));
                value = std::move(children);
            }
            if (order == "post")
                apply(value);
            return value;
        };
        current = rewrite_module(current.get(), false, [&](Value instruction) {
            return rewrite(rewrite, instruction.get(), 0);
        });
        stable = applications->as.array.len == start;
    }
    put(result.get(), "module", std::move(current));
    put(result.get(), "applications", std::move(applications));
    put(result.get(), "iterations", integer(iterations - stable));
    put(result.get(), "reached_fixpoint", boolean(stable));
    return result;
}

Value dialect_patterns(std::string_view op, Request request, Node options)
{
    const auto pattern = request.field("pattern");
    auto result = object();
    if (op == "apply_rewrite" || op == "saturate_rewrites") {
        const auto list = request.field("rules");
        const auto rules = kind(list, MLVM_K_ARRAY) ? items(list)
            : kind(pattern, MLVM_K_OBJECT) ? items(pattern) : std::vector<Node>{};
        if (rules.empty())
            throw std::invalid_argument(std::string(op) + " requires 'rules' or a 'pattern' with source/target");
        if (op == "saturate_rewrites")
            return saturate_patterns(request, options, rules);
        long long applied = 0;
        auto rewritten = rewrite_module(request.input, true, [&](Value instruction) {
            for (auto rule : rules) {
                auto bindings = object();
                const auto source = mapping(get(rule, "source"));
                if (match(source.get(), instruction.get(), bindings.get())) {
                    const auto target = mapping(get(rule, "target"));
                    const auto replacement = instantiate(target.get(), bindings.get());
                    fields(replacement.get(), [&](const char *key, Node value) {
                        put(instruction.get(), key, clone(value));
                    });
                    ++applied;
                    break;
                }
            }
            return instruction;
        });
        put(result.get(), "module", std::move(rewritten));
        put(result.get(), "applied", integer(applied));
        return result;
    }
    if (!kind(pattern, MLVM_K_OBJECT))
        throw std::invalid_argument("dialect patterns require a 'pattern' mapping");
    auto source = mapping(get(pattern, "source"));
    if (op == "define_pattern") {
        const auto name = str(get(pattern, "name"), "rule_" + str(get(source.get(), "op"), "anon"));
        const auto dialect = str(first({get(pattern, "dialect"), get(request.input, "dialect")}), "custom");
        auto described = object();
        put(described.get(), "name", string(dialect));
        put(described.get(), "operations", object());
        put(result.get(), "core_dialect", core_dialect("register_operation", described.get(), source.get()));
        auto definition = object();
        put(definition.get(), "name", string(name));
        put(definition.get(), "dialect", string(dialect));
        put(definition.get(), "source", std::move(source));
        put(definition.get(), "target", mapping(get(pattern, "target")));
        put(result.get(), "pattern", std::move(definition));
        return result;
    }
    const auto normalized = rewrite_module(request.input, true, [](Value value) { return value; });
    auto matches = array();
    instructions(normalized.get(), [&](Node function, Node block, size_t index, Node instruction) {
        auto bindings = object();
        if (match(source.get(), instruction, bindings.get())) {
            auto row = object();
            put(row.get(), "function", string(str(get(function, "name"), "anonymous")));
            put(row.get(), "block", string(str(get(block, "name"), "entry")));
            put(row.get(), "position", integer(index));
            put(row.get(), "bindings", std::move(bindings));
            push(matches.get(), std::move(row));
        }
    });
    put(result.get(), "total", integer(matches->as.array.len));
    put(result.get(), "matches", std::move(matches));
    return result;
}

Value build_source_map(Node input)
{
    auto result = object();
    auto entries = array();
    auto functions = object();
    auto files = object();
    for (auto function : items(get(input, "functions"))) {
        const auto name = str(get(function, "name"), "anonymous");
        for (auto block : items(get(function, "blocks"))) {
            const auto label = str(get(block, "name"), "entry");
            auto sequence = items(get(block, "instructions"));
            const auto terminator = get(block, "terminator");
            if (truth(terminator))
                sequence.push_back(terminator);
            for (size_t index = 0; index < sequence.size(); ++index) {
                const auto instruction = sequence[index];
                const auto location = get(instruction, "location");
                if (!kind(location, MLVM_K_OBJECT))
                    continue;
                auto row = object();
                const auto file = str(get(location, "file"));
                put(row.get(), "function", string(name));
                put(row.get(), "block", string(label));
                put(row.get(), "index", integer(index));
                for (auto key : {"op", "result"}) {
                    const auto value = get(instruction, key);
                    put(row.get(), key, value ? clone(value) : string(""));
                }
                put(row.get(), "location", clone(location));
                push(entries.get(), std::move(row));
                put(functions.get(), name, integer(count(get(functions.get(), name)) + 1));
                put(files.get(), file, integer(count(get(files.get(), file)) + 1));
            }
        }
    }
    put(result.get(), "count", integer(entries->as.array.len));
    put(result.get(), "entries", std::move(entries));
    put(result.get(), "by_function", std::move(functions));
    put(result.get(), "by_file", std::move(files));
    return result;
}

Value source_map(std::string_view op, Request request, Node options)
{
    if (op == "build_source_map")
        return build_source_map(request.input);
    auto result = object();
    if (op == "describe_source_map") {
        put(result.get(), "source_kernel", string("ilkern.meta.source_map"));
        put(result.get(), "consumers", strings({"DomDBG", "Domfmt", "ilkern.backend.perf_profile"}));
        put(result.get(), "encodings", strings({"inline-json", "dwarf", "pdb"}));
        put(result.get(), "location_fields", strings({"file", "line", "column", "end_line", "end_column"}));
        return result;
    }
    if (op != "resolve_location")
        return {};
    auto map = get(request.input, "source_map");
    if (!truth(map))
        map = get(request.payload, "source_map");
    Value built;
    if (!get(map, "entries")) {
        built = build_source_map(first({get(request.input, "module"), request.input}));
        map = built.get();
    }
    const auto file = first({get(request.input, "file"), get(options, "file")});
    const auto line = first({get(request.input, "line"), get(options, "line")});
    auto matches = array();
    const bool filter_line = line && !kind(line, MLVM_K_NULL);
    const auto line_number = filter_line ? count(line) : 0;
    for (auto entry : items(get(map, "entries"))) {
        const auto location = get(entry, "location");
        if (file && !kind(file, MLVM_K_NULL) && str(get(location, "file")) != str(file))
            continue;
        if (filter_line) {
            const auto start = count(get(location, "line"));
            const auto end = count(get(location, "end_line"), start);
            if (line_number < start || line_number > end)
                continue;
        }
        push(matches.get(), clone(entry));
    }
    auto query = object();
    put(query.get(), "file", clone(file));
    put(query.get(), "line", clone(line));
    put(result.get(), "count", integer(matches->as.array.len));
    put(result.get(), "query", std::move(query));
    put(result.get(), "matches", std::move(matches));
    return result;
}

constexpr std::string_view directive_names[] = {
    ".module", ".profile", ".dialects", ".package", ".extern", ".funcsig",
    ".global", ".struct", ".union", ".typedef", ".section", ".text", ".data",
    ".rodata", ".bss", ".func", ".endfunc", ".bb", ".meta",
    ".define", ".equ", ".set", ".undef", ".include", ".incbin", ".incdir",
    ".if", ".ifdef", ".ifndef", ".ifeq", ".ifne", ".elseif", ".else", ".endif",
    ".macro", ".endm", ".invoke", ".repeat", ".endrep", ".while", ".endwhile",
    ".script", ".lua", ".end", ".error", ".warning", ".info", ".assert",
};

Value directive_import(std::string_view op, Request request)
{
    auto result = object();
    if (op == "describe_directives") {
        put(result.get(), "source_kernel", string("ilkern.frontend.directive_import"));
        put(result.get(), "phase_order", strings({"preprocessor", "extens1bl", "ast_and_types",
                                                   "symbol_pass", "codegen", "relocation"}));
        put(result.get(), "directives", strings(directive_names));
        put(result.get(), "feeds", strings({"ilkern.frontend.directive_emit", "domil.textual.parser"}));
        return result;
    }
    if (op != "scan_directives")
        return {};
    const auto owned_source = str(first({get(request.input, "source"), get(request.payload, "source")}));
    std::string_view source(owned_source);
    auto directives = array();
    auto kinds = object();
    for (long long line = 1; !source.empty(); ++line) {
        constexpr std::string_view line_breaks = "\r\n\v\f\x1c\x1d\x1e";
        const auto newline = source.find_first_of(line_breaks);
        const auto record = trim(source.substr(0, newline));
        if (newline == std::string_view::npos) {
            source = {};
        } else {
            const bool crlf = source.substr(newline).starts_with("\r\n");
            source.remove_prefix(newline + (crlf ? 2 : 1));
        }
        if (!record.starts_with('.'))
            continue;
        const auto end = record.find_first_of(" \t\r\n\v\f");
        const auto name = record.substr(0, end);
        if (std::find(std::begin(directive_names), std::end(directive_names), name) == std::end(directive_names))
            continue;
        auto row = object();
        put(row.get(), "line", integer(line));
        put(row.get(), "directive", string(name));
        put(row.get(), "argument", string(trim(record.substr(name.size()))));
        push(directives.get(), std::move(row));
        put(kinds.get(), name, integer(count(get(kinds.get(), name)) + 1));
    }
    put(result.get(), "count", integer(directives->as.array.len));
    put(result.get(), "directives", std::move(directives));
    put(result.get(), "kinds", std::move(kinds));
    return result;
}

void emission_fields(Node record, std::initializer_list<std::string_view> supported)
{
    if (!kind(record, MLVM_K_OBJECT))
        throw std::invalid_argument("DOMIL emission requires object records");
    fields(record, [&](std::string_view key, Node value) {
        const auto empty_container = (kind(value, MLVM_K_ARRAY) && !value->as.array.len) ||
                                     (kind(value, MLVM_K_OBJECT) && !value->as.object.len);
        if (std::ranges::find(supported, key) == supported.end() &&
            !kind(value, MLVM_K_NULL) && !empty_container)
            throw std::invalid_argument("DOMIL emission does not support field '" + std::string(key) + "'");
    });
}

std::string_view emission_identifier(std::string_view name, std::string_view field, bool reg = false)
{
    const auto letter = [](char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_';
    };
    auto content = name;
    if (reg) {
        if (!content.starts_with('%'))
            throw std::invalid_argument(std::string(field) + " must start with '%'");
        content.remove_prefix(1);
    }
    if (content.empty() || (!reg && !letter(content.front())) ||
        !std::ranges::all_of(content, [&](char ch) { return letter(ch) || ch == '.' || (ch >= '0' && ch <= '9'); }))
        throw std::invalid_argument("invalid DOMIL " + std::string(field));
    return name;
}

std::vector<Node> emission_list(Node record, std::string_view field)
{
    const auto values = get(record, field);
    if (values && !kind(values, MLVM_K_ARRAY))
        throw std::invalid_argument(std::string(field) + " must be an array");
    return items(values);
}

std::string_view emission_type(Node value)
{
    const auto type = text(value, value ? "" : "void");
    const auto stars = type.find('*');
    const auto base = type.substr(0, stars);
    if (stars != type.npos && type.find_first_not_of('*', stars) != type.npos)
        throw std::invalid_argument("unsupported DOMIL type");
    if (!base.empty() || stars == type.npos)
        emission_identifier(base, "type");
    return type;
}

template<typename Emit>
std::string emission_join(Node record, std::string_view field, Emit emit)
{
    std::string result;
    for (auto item : emission_list(record, field)) {
        if (!result.empty())
            result += ", ";
        result += emit(item);
    }
    return result;
}

std::string_view emission_result(Node record)
{
    const auto results = emission_list(record, "results");
    if (results.size() > 1)
        throw std::invalid_argument("DOMIL text supports at most one result type");
    return emission_type(results.empty() ? nullptr : results.front());
}

std::string emission_literal(Node value, bool symbol = false)
{
    if (kind(value, MLVM_K_OBJECT) || kind(value, MLVM_K_ARRAY))
        throw std::invalid_argument("DOMIL text supports only scalar literals in this context");
    if (const auto raw = text(value); symbol && raw.starts_with('@')) {
        emission_identifier(raw.substr(1), "symbol");
        return std::string(raw);
    }
    if (kind(value, MLVM_K_STRING)) {
        // DomIL's textual decoder accepts quote, backslash, newline and tab.
        // Its sequential escape replacements cannot preserve all backslashes.
        for (auto ch : text(value))
            if (ch == '\\' || (static_cast<unsigned char>(ch) < 0x20 && ch != '\n' && ch != '\t'))
                throw std::invalid_argument("unsupported character in DOMIL string literal");
    }
    std::string literal;
    append_json(literal, value);
    return literal;
}

std::string emission_operand(Node value)
{
    if (!kind(value, MLVM_K_STRING))
        return emission_literal(value);
    const auto raw = text(value);
    if (raw.starts_with('%'))
        return std::string(emission_identifier(raw, "register", true));
    if (raw.starts_with('"') && raw.ends_with('"') && raw.size() >= 2 &&
        raw.substr(1, raw.size() - 2).find_first_of("\"\\\r\n") == raw.npos)
        return std::string(raw);
    if (raw.starts_with('.') && raw.size() > 1)
        return "." + std::string(emission_identifier(raw.substr(1), "operand"));
    if (raw.find_first_of("0123456789-") == 0) {
        long long decimal = 0;
        double floating = 0;
        const auto end = raw.data() + raw.size();
        const auto int_parse = std::from_chars(raw.data(), end, decimal);
        const auto float_parse = std::from_chars(raw.data(), end, floating);
        auto hex = raw;
        if (hex.starts_with('-'))
            hex.remove_prefix(1);
        const bool hexadecimal = (hex.starts_with("0x") || hex.starts_with("0X")) && hex.size() > 2 &&
            hex.substr(2).find_first_not_of("0123456789abcdefABCDEF") == hex.npos;
        if (hexadecimal || (int_parse.ec == std::errc{} && int_parse.ptr == end) ||
            (float_parse.ec == std::errc{} && float_parse.ptr == end && std::isfinite(floating)))
            return std::string(raw);
    }
    return std::string(emission_identifier(raw, "operand"));
}

std::string emission_effects(Node record)
{
    const auto effects = emission_join(record, "effects", [](Node effect) {
        return emission_identifier(text(effect), "effect");
    });
    return effects.empty() ? std::string{} : " !{ " + effects + " }";
}

void emit_instruction(std::string &source, Node instruction, bool terminator)
{
    emission_fields(instruction, {"op", "result", "type", "operands", "value", "effects", "location"});
    const auto op = emission_identifier(text(get(instruction, "op"), "nop"), "opcode");
    constexpr std::string_view terminators[] = {"core.br", "core.cbr", "control.br", "control.cbr",
                                                "br", "cbr", "jump", "ret", "return", "switch"};
    const bool transfers = op.ends_with(".return") || op.ends_with(".ret") ||
                           std::ranges::find(terminators, op) != std::end(terminators);
    if (transfers != terminator)
        throw std::invalid_argument("DOMIL terminator must appear in the terminator field");
    source += "    ";
    if (const auto result = get(instruction, "result"); truth(result)) {
        if (terminator)
            throw std::invalid_argument("DOMIL terminator cannot define a result");
        source += emission_identifier(text(result), "result", true);
        source += " = ";
    }
    source += op;
    auto args = emission_join(instruction, "operands", emission_operand);
    if (const auto scalar = get(instruction, "value")) {
        if (!args.empty())
            throw std::invalid_argument("DOMIL emission requires either operands or a scalar value");
        if (op == "const" || op == "core.const")
            args = emission_literal(scalar);
        else if (terminator && (op == "ret" || op == "return" || op.ends_with(".return") || op.ends_with(".ret")))
            args = emission_operand(scalar);
        else
            throw std::invalid_argument("DOMIL scalar value field requires const or return");
    }
    if (!args.empty())
        source += " " + args;
    const auto type = emission_type(get(instruction, "type"));
    if (type != "void") {
        source += " : ";
        source += type;
    }
    source += emission_effects(instruction);
    if (const auto location = get(instruction, "location"); truth(location)) {
        emission_fields(location, {"file", "line", "column"});
        const auto file = get(location, "file");
        const auto line = get(location, "line");
        const auto column = get(location, "column");
        if (!kind(file, MLVM_K_STRING) || !kind(line, MLVM_K_INTEGER) || line->as.integer < 0 ||
            (column && (!kind(column, MLVM_K_INTEGER) || column->as.integer < 1)))
            throw std::invalid_argument("invalid DOMIL source location");
        source += " @ " + emission_literal(file) + ":" + std::to_string(line->as.integer) +
                  ":" + std::to_string(column ? column->as.integer : 1);
    }
    source += '\n';
}

std::string emit_module(Node input)
{
    emission_fields(input, {"name", "profile", "dialects", "declarations", "globals", "functions", "metadata"});
    std::string source = ".module ";
    source += emission_identifier(text(get(input, "name"), "module"), "module name");
    source += '\n';
    if (auto profile = get(input, "profile"); truth(profile)) {
        source += ".profile ";
        source += emission_identifier(text(profile), "profile");
        source += '\n';
    }
    const auto dialects = emission_join(input, "dialects", [](Node dialect) {
        return emission_identifier(text(dialect), "dialect");
    });
    if (!dialects.empty())
        source += ".dialects " + dialects + "\n";
    if (const auto metadata = get(input, "metadata"); metadata && !kind(metadata, MLVM_K_OBJECT))
        throw std::invalid_argument("DOMIL metadata must be an object");
    fields(get(input, "metadata"), [&](std::string_view key, Node value) {
        source += ".meta ";
        source += emission_identifier(key, "metadata key");
        source += " " + emission_literal(value) + "\n";
    });
    const auto linkage = [&](Node record) {
        if (const auto value = get(record, "linkage"); truth(value)) {
            source += " linkage ";
            source += emission_identifier(text(value), "linkage");
        }
        source += '\n';
    };
    for (auto declaration : emission_list(input, "declarations")) {
        emission_fields(declaration, {"name", "params", "results", "linkage"});
        source += ".extern ";
        source += emission_identifier(text(get(declaration, "name")), "declaration name");
        source += " : (" + emission_join(declaration, "params", emission_type) + ") -> ";
        source += emission_result(declaration);
        linkage(declaration);
    }
    for (auto global : emission_list(input, "globals")) {
        emission_fields(global, {"name", "type", "init", "linkage"});
        source += ".global ";
        source += emission_identifier(text(get(global, "name")), "global name");
        if (auto type = get(global, "type")) {
            source += " : ";
            source += emission_type(type);
        }
        if (const auto init = get(global, "init"))
            source += " = " + emission_literal(init, true);
        linkage(global);
    }
    const auto binding = [](Node value) {
        emission_fields(value, {"name", "type"});
        return std::string(emission_identifier(text(get(value, "name")), "binding", true)) +
               ": " + std::string(emission_type(get(value, "type")));
    };
    for (auto function : emission_list(input, "functions")) {
        emission_fields(function, {"name", "params", "results", "entry", "locals", "effects", "blocks"});
        source += "\n.func ";
        source += emission_identifier(text(get(function, "name")), "function name");
        source += "(" + emission_join(function, "params", binding) + ") -> ";
        source += emission_result(function);
        source += emission_effects(function) + "\n";
        const auto locals = emission_join(function, "locals", binding);
        if (!locals.empty())
            source += "    .locals " + locals + "\n";
        const auto blocks = emission_list(function, "blocks");
        const auto entry = blocks.empty() ? "entry" : text(get(blocks.front(), "name"));
        if (const auto requested = get(function, "entry"); requested && text(requested) != entry)
            throw std::invalid_argument("DOMIL function entry must be its first block");
        for (auto block : blocks) {
            emission_fields(block, {"name", "arguments", "predecessors", "successors", "instructions", "terminator"});
            source += ".bb ";
            source += emission_identifier(text(get(block, "name")), "block name");
            const auto arguments = emission_join(block, "arguments", binding);
            if (!arguments.empty())
                source += "(" + arguments + ")";
            source += ':';
            const auto label = [](Node target) { return emission_identifier(text(target), "block label"); };
            const auto pred = emission_join(block, "predecessors", label);
            const auto succ = emission_join(block, "successors", label);
            if (!pred.empty())
                source += " pred(" + pred + ")";
            if (!succ.empty())
                source += " succ(" + succ + ")";
            source += '\n';
            for (auto instruction : emission_list(block, "instructions"))
                emit_instruction(source, instruction, false);
            if (const auto terminator = get(block, "terminator"); !kind(terminator, MLVM_K_NULL) && terminator)
                emit_instruction(source, terminator, true);
        }
        source += ".endfunc\n";
    }
    return source;
}

Value directive_emit(std::string_view op, Request request)
{
    auto result = object();
    if (op == "describe_emit") {
        put(result.get(), "source_kernel", string("ilkern.frontend.directive_emit"));
        put(result.get(), "targets", strings({"textual", "domil-extra"}));
        put(result.get(), "variants", strings({"header-directives", "scalar-module"}));
        put(result.get(), "feeds", strings({"domil.textual.parser"}));
        return result;
    }
    if (op == "emit_source") {
        const auto input = first({get(request.input, "module"), request.input});
        put(result.get(), "source", string(emit_module(input)));
        put(result.get(), "diagnostics", array());
        return result;
    }
    if (op != "emit_directives")
        return {};
    const auto input = kind(request.input, MLVM_K_OBJECT) && truth(request.input)
        ? request.input : get(request.payload, "module");
    if (input && !kind(input, MLVM_K_OBJECT))
        throw std::invalid_argument("emit_directives requires a module mapping");
    std::string source;
    for (auto key : {"name", "profile"})
        if (const auto value = get(input, key); truth(value)) {
            source += std::string_view(key) == "name" ? ".module " : ".profile ";
            source += str(value) + "\n";
        }
    const auto dialects = string_list(get(input, "dialects"));
    if (!dialects.empty())
        source += ".dialects " + join(dialects, ", ") + "\n";
    for (auto declaration : items(get(input, "declarations"))) {
        const auto params = string_list(get(declaration, "params"));
        const auto results = string_list(get(declaration, "results"));
        source += ".extern " + str(get(declaration, "name"), "None") + " : (" + join(params, ", ") +
                  ") -> " + (results.empty() ? std::string("void") : results.front()) + "\n";
    }
    for (auto global : items(get(input, "globals"))) {
        source += ".global " + str(get(global, "name"), "None");
        if (const auto type = get(global, "type"); truth(type))
            source += " : " + str(type);
        if (const auto init = get(global, "init")) {
            source += " = ";
            append_json(source, init);
        }
        source += '\n';
    }
    put(result.get(), "source", string(source));
    put(result.get(), "diagnostics", array());
    return result;
}

bool one_of(std::string_view operation, std::initializer_list<std::string_view> supported)
{
    return std::find(supported.begin(), supported.end(), operation) != supported.end();
}

} // namespace

Value dialects(std::string_view kernel, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *options)
{
    const Request request{data(payload), payload};
    constexpr std::string_view memory_prefix = "ilkern.memory.";
    if (kernel.starts_with(memory_prefix)) {
        const auto stem = kernel.substr(memory_prefix.size());
        if ((stem == "allocator_ffi" && one_of(operation, {"probe_ffi", "plan_allocations", "simulate_allocations"})) ||
            (stem == "bump_allocator" && one_of(operation, {"plan_bump_chunks", "allocate_bump", "reset_bump"})))
            return allocation_kernel(operation, request);
        if (stem == "freelist_allocator" && one_of(operation, {"build_free_lists", "allocate_first_fit", "coalesce_free_ranges"}))
            return freelist(operation, request);
        if (stem == "immix_space" && one_of(operation, {"layout_blocks", "classify_lines", "plan_recycle"}))
            return immix(operation, request);
        if (stem == "large_object_space" && one_of(operation, {"classify_large_objects", "plan_los_allocations", "sweep_large_objects"}))
            return large_objects(operation, request);
        if (stem == "mark_sweep_plan" && one_of(operation, {"build_mark_graph", "trace_reachable", "plan_sweep"}))
            return tracing(operation, request, false);
        if (stem == "semispace_plan" && one_of(operation, {"plan_copying_collection", "evacuate_live_objects", "flip_spaces"}))
            return tracing(operation, request, true);
        if (stem == "generational_plan" && one_of(operation, {"classify_generations", "plan_minor_collection", "promote_survivors"}))
            return generations(operation, request);
        if (stem == "write_barrier" && one_of(operation, {"record_mutations", "lower_write_barriers", "summarize_barrier_cost"}))
            return barriers(operation, request);
        if (stem == "card_table" && one_of(operation, {"build_card_table", "dirty_cards", "scan_cards"}))
            return card_table(operation, request);
        if (stem == "satb_barrier" && one_of(operation, {"snapshot_roots", "enqueue_pre_write", "drain_satb_buffer"}))
            return satb(operation, request);
        if (stem == "gc_scheduler" && one_of(operation, {"build_work_packets", "schedule_gc_tasks", "summarize_pipeline"}))
            return scheduler(operation, request);
        return {};
    }
    if (kernel == "ilkern.dialects.dialect_composition") {
        if (operation == "export_dialect_bundle")
            return export_dialects(request.input);
        if (one_of(operation, {"compose_dialects", "merge_operations", "resolve_conflicts"}))
            return dialect_composition(operation, request);
    }
    if (kernel == "ilkern.dialects.dialect_conversion" &&
        one_of(operation, {"declare_conversion", "convert_module", "convert_types", "check_legality"}))
        return dialect_conversion(operation, request);
    if (kernel == "ilkern.dialects.dialect_evolution" &&
        one_of(operation, {"version_dialect", "upgrade_module", "deprecate_operations", "migrate_dialect"}))
        return dialect_evolution(operation, request);
    if (kernel == "ilkern.dialects.dialect_verifier" &&
        one_of(operation, {"verify_dialect", "check_operation_invariants", "check_operand_arities", "lint_dialect"}))
        return verify_dialect(operation, request.input);
    if (kernel == "ilkern.dialects.dialect_pattern_rewriter" &&
        one_of(operation, {"define_pattern", "match_pattern", "apply_rewrite", "saturate_rewrites"}))
        return dialect_patterns(operation, request, options);
    if (kernel == "ilkern.meta.source_map")
        return source_map(operation, request, options);
    if (kernel == "ilkern.frontend.directive_import")
        return directive_import(operation, request);
    if (kernel == "ilkern.frontend.directive_emit")
        return directive_emit(operation, request);
    return {};
}

} // namespace mlvm::ilkern::detail
