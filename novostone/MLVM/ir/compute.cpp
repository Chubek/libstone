#include "compiler_detail.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace mlvm::ilkern::detail {
namespace {

using Json = const mlvm_k_value *;
using Text = std::string_view;
using Int = long long;
using Fields = std::initializer_list<std::pair<Json, Text>>;

Json field(Fields fields)
{
    for (auto [value, key] : fields)
        if (Json selected = get(value, key))
            return selected;
    return nullptr;
}

bool mapping(Json value) { return value && value->kind == MLVM_K_OBJECT; }
bool sequence(Json value) { return value && value->kind == MLVM_K_ARRAY; }

Value record(Json value)
{
    auto result = mapping(value) ? clone(value) : object();
    if (value && value->kind != MLVM_K_NULL && !mapping(value))
        put(result.get(), "data", clone(value));
    return result;
}

bool truth(Json value)
{
    if (!value)
        return false;
    switch (value->kind) {
    case MLVM_K_NULL: return false;
    case MLVM_K_BOOL: return value->as.boolean;
    case MLVM_K_INTEGER: return value->as.integer != 0;
    case MLVM_K_NUMBER: return value->as.number != 0;
    case MLVM_K_STRING: return *value->as.string != '\0';
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    }
    return false;
}

std::string str(Json value, Text fallback = {}, bool quoted = false)
{
    if (!value)
        return std::string(fallback);
    switch (value->kind) {
    case MLVM_K_STRING: {
        const auto input = text(value);
        if (!quoted)
            return std::string(input);
        const char quote = input.find('\'') != Text::npos && input.find('"') == Text::npos ? '"' : '\'';
        std::string result(1, quote);
        for (const char character : input) {
            if (character == quote || character == '\\')
                result += '\\';
            switch (character) {
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (const auto byte = static_cast<unsigned char>(character); byte < 32 || byte == 127) {
                    constexpr Text hex = "0123456789abcdef";
                    result += "\\x";
                    result += hex[byte >> 4];
                    result += hex[byte & 15];
                } else {
                    result += character;
                }
                break;
            }
        }
        result += quote;
        return result;
    }
    case MLVM_K_BOOL: return value->as.boolean ? "True" : "False";
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        std::array<char, 64> buffer;
        const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value->as.number);
        std::string converted(buffer.data(), result.ptr);
        if (converted.find_first_of(".eE") == std::string::npos && std::isfinite(value->as.number))
            converted += ".0";
        return converted;
    }
    case MLVM_K_NULL: return "None";
    case MLVM_K_ARRAY: {
        std::string result = "[";
        for (size_t i = 0; i < value->as.array.len; ++i) {
            if (i)
                result += ", ";
            result += str(value->as.array.items[i], {}, true);
        }
        return result + "]";
    }
    case MLVM_K_OBJECT: {
        std::string result = "{";
        for (size_t i = 0; i < value->as.object.len; ++i) {
            if (i)
                result += ", ";
            const auto key = string(value->as.object.keys[i]);
            result += str(key.get(), {}, true) + ": " + str(value->as.object.values[i], {}, true);
        }
        return result + "}";
    }
    }
    throw std::invalid_argument("unknown MLVM value kind");
}

Text stripped(Text value)
{
    constexpr Text whitespace = " \t\r\n\f\v";
    const auto first = value.find_first_not_of(whitespace);
    if (first == Text::npos)
        return {};
    return value.substr(first, value.find_last_not_of(whitespace) - first + 1);
}

Int int_value(Json value, Int fallback, Text name)
{
    if (!value)
        return fallback;
    if (value->kind == MLVM_K_INTEGER)
        return value->as.integer;
    if (value->kind == MLVM_K_BOOL)
        return value->as.boolean;
    if (value->kind == MLVM_K_NUMBER) {
        const double number = value->as.number;
        const double limit = std::ldexp(1.0, std::numeric_limits<Int>::digits);
        if (std::isfinite(number) && number >= -limit && number < limit)
            return static_cast<Int>(number);
    }
    if (value->kind == MLVM_K_STRING) {
        auto spelling = stripped(text(value));
        if (spelling.starts_with("+") && !spelling.substr(1).starts_with("-"))
            spelling.remove_prefix(1);
        Int result;
        if (!spelling.empty()) {
            const auto parsed = std::from_chars(spelling.data(), spelling.data() + spelling.size(), result);
            if (parsed.ec == std::errc{} && parsed.ptr == spelling.data() + spelling.size())
                return result;
        }
    }
    throw std::invalid_argument(std::string(name) + " must be an integer");
}

double real_value(Json value, double fallback, Text name)
{
    if (!value)
        return fallback;
    if (value->kind == MLVM_K_INTEGER)
        return static_cast<double>(value->as.integer);
    if (value->kind == MLVM_K_BOOL)
        return value->as.boolean;
    if (value->kind == MLVM_K_NUMBER)
        return value->as.number;
    if (value->kind == MLVM_K_STRING) {
        auto spelling = stripped(text(value));
        if (spelling.starts_with("+") && !spelling.substr(1).starts_with("-"))
            spelling.remove_prefix(1);
        double result;
        if (!spelling.empty()) {
            const auto parsed = std::from_chars(spelling.data(), spelling.data() + spelling.size(), result);
            if (parsed.ec == std::errc{} && parsed.ptr == spelling.data() + spelling.size())
                return result;
        }
    }
    throw std::invalid_argument(std::string(name) + " must be a number");
}

std::string lowercase(std::string value)
{
    for (char &character : value)
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    return value;
}

Value strings(std::initializer_list<Text> values)
{
    auto result = array();
    for (Text value : values)
        push(result.get(), string(value));
    return result;
}

Value values(Json source)
{
    auto result = array();
    for (Json value : items(source))
        push(result.get(), clone(value));
    return result;
}

Int count(Json value)
{
    return static_cast<Int>(value->as.array.len);
}

template<typename Range>
Value integers(const Range &source)
{
    auto result = array();
    for (Int value : source)
        push(result.get(), integer(value));
    return result;
}

void set_default(mlvm_k_value *value, Text key, Value fallback)
{
    if (!get(value, key))
        put(value, key, std::move(fallback));
}

Int product(Int a, Int b)
{
    constexpr auto min = std::numeric_limits<Int>::min();
    constexpr auto max = std::numeric_limits<Int>::max();
    if ((a > 0 && (b > max / a || b < min / a)) ||
        (a < 0 && ((b > 0 && a < min / b) || (b < 0 && a < max / b))))
        throw std::invalid_argument("thread count exceeds the integer range");
    return a * b;
}

Int ceiling_divide(Int total, Int size)
{
    if (size <= 0)
        throw std::invalid_argument("wave_size must be positive");
    return total / size + (total % size > 0);
}

std::array<Int, 3> dims3(Json value, bool clamp)
{
    std::array<Int, 3> result{1, 1, 1};
    const auto input = items(value);
    for (size_t i = 0; i < std::min(result.size(), input.size()); ++i) {
        const Int dimension = int_value(input[i], 1, "thread dimension");
        result[i] = clamp ? std::max<Int>(dimension, 1) : dimension;
    }
    return result;
}

template<typename Range>
Int thread_count(const Range &dimensions)
{
    Int total = 1;
    for (const Int dimension : dimensions)
        total = product(total, dimension);
    return total;
}

enum ComputeKind { lower, launch, memory, barrier, resources };

struct Backend {
    Text name;
    Text display;
    std::array<Text, 4> aliases;
    Text artifact;
    Text model;
    std::array<Text, 4> operations;
    std::array<size_t, 5> routing;
    Text input;
    Text backend_output;
    Text container;
    Int wave;
    Int max_workgroup;
    Int max_shared;
    std::array<Text, 4> spaces;
    std::initializer_list<Text> scopes;
    std::initializer_list<std::pair<Text, Text>> execution_models;
};

const Backend backends[] = {
    {"amdgpu", "AMDGPU", {"gcn", "rocm", "hip"}, "amdgpu_code_object", "kernarg_and_descriptors",
     {"lower_amdgpu", "lower_tensor_ops", "lower_memory_space", "manage_wavefronts"},
     {0, 3, 2, 3, 2}, "amdgpu_mir", "amdgpu_mir", "elf", 64, 1024, 65536,
     {"addrspace(1)", "LDS/addrspace(3)", "addrspace(5)", "addrspace(4)"},
     {"workgroup", "device", "system"}, {{"kernel", "AMDGPU_HSA_Kernel"}, {"device", "AMDGPU_Device"}}},
    {"directx", "DirectX", {"dxil", "dxbc", "hlsl", "d3d"}, "dxil_module", "register_spaces",
     {"lower_dxil", "lower_wave_ops", "lower_resource_ops", "manage_resource_bindings"},
     {0, 1, 2, 1, 3}, "dxil_ir", "dxil_module", "dxil", 32, 1024, 32768,
     {"UAV/SRV", "groupshared", "local", "cbuffer"}, {"group", "device"},
     {{"cs", "Compute"}, {"vs", "Vertex"}, {"ps", "Pixel"}, {"lib", "Library"}, {"ms", "Mesh"},
      {"as", "Amplification"}, {"gs", "Geometry"}, {"hs", "Hull"}, {"ds", "Domain"}}},
    {"nvptx", "NVPTX", {"ptx", "cuda", "nvidia"}, "nvptx_mir", "param_and_global",
     {"lower_nvptx", "lower_lane_ops", "lower_global_memory", "manage_thread_blocks"},
     {0, 3, 2, 1, 2}, "nvptx_mir", "nvptx_mir", "ptx", 32, 1024, 49152,
     {".global", ".shared", ".local", ".const"}, {"block", "device", "system"},
     {{"kernel", "PTX .entry"}, {"device", "PTX .func"}}},
    {"spirv", "SPIR-V", {"spv", "vulkan", "opencl"}, "spirv_module", "descriptor_sets",
     {"lower_spirv", "lower_workgroup", "lower_subgroup", "manage_descriptor_sets"},
     {0, 1, 1, 2, 3}, "spirv_ir", "spirv_module", "spv", 32, 128, 32768,
     {"StorageBuffer/Uniform", "Workgroup", "Function", "UniformConstant"},
     {"Workgroup", "Device", "Subgroup"}, {{"kernel", "Kernel"}, {"glcompute", "GLCompute"},
                                         {"vertex", "Vertex"}, {"fragment", "Fragment"}, {"compute", "GLCompute"}}},
};

std::string target_key(std::string key)
{
    key = lowercase(std::move(key));
    std::erase_if(key, [](char character) { return character == '-' || character == '_'; });
    return key;
}

std::string compute_target(Json payload, Json source)
{
    Json config = get(source, "compute");
    Json value = field({{payload, "target"}, {payload, "backend"}, {config, "target"},
                        {source, "target"}, {source, "backend"}});
    auto key = target_key(truth(value) ? str(value) : "spirv");
    for (const auto &backend : backends)
        if (!key.empty() && std::ranges::find(backend.aliases, key) != backend.aliases.end())
            return std::string(backend.name);
    return key;
}

const Backend &backend_for(Text name)
{
    for (const auto &backend : backends)
        if (backend.name == name)
            return backend;
    throw std::invalid_argument("unsupported compute backend: " + std::string(name));
}

Value backend_operations(const Backend &backend)
{
    auto result = array();
    for (Text operation : backend.operations)
        push(result.get(), string(operation));
    return result;
}

std::string binformat(const Backend &backend)
{
    return "domainlet.bekern.arch." + std::string(backend.name) + "_binformat";
}

constexpr std::array<Text, 5> kinds{"lower", "launch", "memory", "barrier", "resources"};

Value backend_descriptor(const Backend &backend)
{
    auto result = object();
    put(result.get(), "name", string(backend.name));
    put(result.get(), "display", string(backend.display));
    put(result.get(), "module", string("domainlet.bekern.arch." + std::string(backend.name) + "_compute"));
    put(result.get(), "binformat", string(binformat(backend)));
    auto aliases = array();
    for (Text alias : backend.aliases)
        if (!alias.empty())
            push(aliases.get(), string(alias));
    put(result.get(), "aliases", std::move(aliases));
    put(result.get(), "artifact", string(backend.artifact));
    put(result.get(), "resource_model", string(backend.model));
    auto operations = object();
    for (size_t i = 0; i < kinds.size(); ++i)
        put(operations.get(), kinds[i], string(backend.operations[backend.routing[i]]));
    put(result.get(), "operations", std::move(operations));
    return result;
}

Value success(Text operation, Value value)
{
    auto result = object();
    put(result.get(), "status", string("ok"));
    put(result.get(), "operation", string(operation));
    put(result.get(), "value", std::move(value));
    put(result.get(), "diagnostics", array());
    return result;
}

Value backend_error(Text operation, Text code, Text message, Value available = {})
{
    auto result = success(operation, object());
    put(result.get(), "status", string("error"));
    auto diagnostic = object();
    put(diagnostic.get(), "severity", string("error"));
    put(diagnostic.get(), "code", string(code));
    put(diagnostic.get(), "message", string(message));
    if (available)
        put(diagnostic.get(), "available_operations", std::move(available));
    push(get(result.get(), "diagnostics"), std::move(diagnostic));
    return result;
}

Value native_backend(const Backend &backend, Text operation, Json payload)
{
    Int wave = int_value(get(payload, "wave_size"), backend.wave, "wave_size");
    if (const auto raw = get(payload, "wave_size"); raw && !truth(raw))
        wave = 32;
    if (wave <= 0 || (wave & (wave - 1)))
        throw std::invalid_argument(std::string(operation) + ": wave_size must be a positive power of two");

    std::vector<Int> dimensions;
    for (Text key : {"workgroup", "workgroup_size", "block_size", "local_size", "threads"}) {
        const auto raw = get(payload, key);
        if (raw && (sequence(raw) || raw->kind == MLVM_K_INTEGER || raw->kind == MLVM_K_BOOL))
            for (Json item : items(raw))
                dimensions.push_back(std::max<Int>(1, int_value(item, 1, key)));
        if (!dimensions.empty())
            break;
    }
    if (dimensions.empty())
        dimensions.push_back(1);
    const Int total = thread_count(dimensions);
    const Int max_workgroup = int_value(get(payload, "max_workgroup_size"), backend.max_workgroup,
                                       "max_workgroup_size");
    const Json shared_value = field({{payload, "shared_memory_bytes"}, {payload, "groupshared_bytes"}});
    const Int shared = truth(shared_value) ? int_value(shared_value, 0, "shared_memory_bytes") : 0;
    const auto stage = lowercase(str(field({{payload, "stage"}, {payload, "execution_model"}}), "kernel"));
    Text execution = "kernel";
    for (auto [name, model] : backend.execution_models)
        if (name == stage || name == "kernel")
            execution = model;

    auto result = object();
    put(result.get(), "architecture", string(backend.name));
    put(result.get(), "policy", string(operation));
    put(result.get(), "execution_model", string(execution));
    put(result.get(), "workgroup", integers(dimensions));
    put(result.get(), "total_threads", integer(total));
    put(result.get(), "max_workgroup_size", integer(max_workgroup));
    put(result.get(), "wave_size", integer(wave));
    put(result.get(), "waves", integer(ceiling_divide(total, wave)));
    auto spaces = object();
    constexpr std::array<Text, 4> space_keys{"global", "shared", "private", "constant"};
    for (size_t i = 0; i < space_keys.size(); ++i)
        put(spaces.get(), space_keys[i], string(backend.spaces[i]));
    if (backend.name == "amdgpu")
        put(spaces.get(), "flat", string("flat"));
    if (backend.name == "nvptx")
        put(spaces.get(), "local", string(".local"));
    put(result.get(), "barrier_scopes", strings(backend.scopes));
    put(result.get(), "shared_memory_bytes", integer(shared));
    put(result.get(), "max_shared_memory_bytes", integer(backend.max_shared));
    put(result.get(), "valid", boolean(total <= max_workgroup && shared <= backend.max_shared));
    auto violations = array();
    if (total > max_workgroup) {
        auto violation = object();
        put(violation.get(), "kind", string("workgroup-too-large"));
        put(violation.get(), "total_threads", integer(total));
        put(violation.get(), "limit", integer(max_workgroup));
        push(violations.get(), std::move(violation));
    }
    if (shared > backend.max_shared) {
        auto violation = object();
        put(violation.get(), "kind", string("shared-memory-exceeded"));
        put(violation.get(), "bytes", integer(shared));
        put(violation.get(), "limit", integer(backend.max_shared));
        push(violations.get(), std::move(violation));
    }
    put(result.get(), "violations", std::move(violations));

    if (operation == "lower_memory_space" || operation == "lower_global_memory") {
        const auto space = lowercase(str(field({{payload, "space"}, {payload, "memory_space"}}), "global"));
        put(result.get(), "space", string(space));
        put(result.get(), "lowered_space", string(text(get(spaces.get(), space), backend.spaces[0])));
    }
    put(result.get(), "memory_spaces", std::move(spaces));
    if (operation == "manage_wavefronts" || operation == "lower_subgroup" ||
        operation == "lower_wave_ops" || operation == "lower_lane_ops") {
        const Json subgroup = get(payload, "subgroup_size");
        const Int size = truth(subgroup) ? int_value(subgroup, wave, "subgroup_size") : wave;
        put(result.get(), "barrier_scope", string(lowercase(str(get(payload, "scope"), "workgroup"))));
        put(result.get(), "subgroup_size", integer(size));
        put(result.get(), "lane_mask_bits", integer(size));
    }
    if (operation == "lower_tensor_ops") {
        const Json shape = field({{payload, "shape"}, {payload, "tensor_shape"}});
        if (sequence(shape) || !shape) {
            std::vector<Int> dimensions;
            for (Json dimension : items(shape))
                dimensions.push_back(int_value(dimension, 1, "tensor shape"));
            if (!shape)
                dimensions = {1, 1};
            put(result.get(), "tensor_shape", integers(dimensions));
        }
        put(result.get(), "fragment", string(str(get(payload, "fragment"), "row_major")));
    }
    if (operation == "manage_descriptor_sets" || operation == "lower_resource_ops" ||
        operation == "manage_resource_bindings") {
        const auto sets = field({{payload, "descriptor_sets"}, {payload, "set_count"}});
        put(result.get(), "descriptor_sets", integer(truth(sets) ? int_value(sets, 1, "descriptor_sets") : 1));
        put(result.get(), "binding_space", string(str(get(payload, "space"), "space0")));
    }
    return result;
}

Value run_backend(const Backend &backend, Text operation, Json payload)
{
    if (std::ranges::find(backend.operations, operation) == backend.operations.end())
        return backend_error(operation, "unsupported-operation",
                             "bekern.arch." + std::string(backend.name) + "_compute does not advertise operation '" +
                                 std::string(operation) + "'",
                             backend_operations(backend));
    try {
        return success(operation, native_backend(backend, operation, payload));
    } catch (const std::invalid_argument &error) {
        return backend_error(operation, "invalid-input", error.what());
    }
}

Value run_backend(Text target, ComputeKind kind, Json payload)
{
    const auto &backend = backend_for(target);
    return run_backend(backend, backend.operations[backend.routing[kind]], payload);
}

Value launch_geometry(Text operation, Json payload)
{
    if (operation != "normalize_launch_geometry" && operation != "estimate_occupancy" &&
        operation != "lower_launch_geometry")
        return {};
    const auto source = data(payload);
    const auto config = get(source, "compute");
    const auto target = compute_target(payload, source);
    const auto threads = dims3(field({{payload, "threads_per_group"}, {config, "threads_per_group"}}), true);
    const auto groups = dims3(field({{payload, "groups"}, {payload, "grid"}, {config, "groups"}}), true);
    const Int per_group = thread_count(threads);
    const Int wave = int_value(field({{payload, "wave_size"}, {config, "wave_size"}}), 32, "wave_size");
    if (wave <= 0)
        throw std::invalid_argument("wave_size must be positive");

    auto result = object();
    put(result.get(), "target", string(target));
    put(result.get(), "threads_per_group", integers(threads));
    put(result.get(), "groups", integers(groups));
    put(result.get(), "total_threads", integer(product(per_group, thread_count(groups))));
    put(result.get(), "wave_size", integer(wave));
    if (operation != "normalize_launch_geometry") {
        const Int waves = ceiling_divide(per_group, wave);
        const Int max_waves = int_value(field({{payload, "max_waves_per_cu"}, {payload, "max_warps_per_sm"}}),
                                       64, "max_waves_per_cu");
        put(result.get(), "waves_per_group", integer(waves));
        put(result.get(), "groups_per_compute_unit", integer(std::max<Int>(1, max_waves / waves)));
    }
    if (operation == "lower_launch_geometry")
        put(result.get(), "backend", run_backend(target, launch, result.get()));
    return result;
}

std::string opcode(Json instruction, Text fallback = {})
{
    return str(field({{instruction, "op"}, {instruction, "opcode"}}), fallback);
}

bool memory_opcode(Text opcode)
{
    constexpr std::array<Text, 8> operations{
        "load", "store", "atomic", "barrier", "texture", "sample", "image_load", "image_store"};
    return std::ranges::find(operations, opcode) != operations.end();
}

std::string address_space(Json instruction, bool compute_ir)
{
    const Json raw = field({{instruction, "address_space"}, {instruction, "space"}});
    auto name = lowercase(truth(raw) ? str(raw) : "global");
    if (name == "device" || name == "storage")
        return "global";
    if (name == "shared" || name == "groupshared" || (!compute_ir && name == "lds"))
        return "workgroup";
    if (name == "local")
        return "private";
    if (name == "uniform")
        return "constant";
    if (name == "texture" || name == "image" || name == "sampler" ||
        (compute_ir && (name == "uav" || name == "srv")))
        return "resource";
    return name;
}

std::vector<Json> flattened(Json source)
{
    std::vector<Json> instructions;
    for (Json function : items(get(source, "functions")))
        for (Json block : items(get(function, "blocks"))) {
            const auto block_instructions = items(get(block, "instructions"));
            instructions.insert(instructions.end(), block_instructions.begin(), block_instructions.end());
        }
    return instructions;
}

Value memory_model(Text operation, Json payload)
{
    if (operation != "normalize_memory_model" && operation != "plan_barriers" &&
        operation != "lower_memory_ops")
        return {};
    const auto source = data(payload);
    const auto target = compute_target(payload, source);
    auto instructions = flattened(source);
    if (instructions.empty())
        instructions = items(get(payload, "memory_ops"));

    auto operations = array();
    auto barriers = array();
    for (size_t index = 0; index < instructions.size(); ++index) {
        const auto instruction = instructions[index];
        const auto op = opcode(instruction);
        if (!memory_opcode(op))
            continue;
        auto item = record(instruction);
        put(item.get(), "index", integer(static_cast<Int>(index)));
        put(item.get(), "address_space", string(address_space(instruction, false)));
        push(operations.get(), std::move(item));
        if (operation != "normalize_memory_model" && op == "barrier") {
            auto synchronization = object();
            put(synchronization.get(), "index", integer(static_cast<Int>(index)));
            for (auto [key, fallback] : {std::pair{"scope", "workgroup"}, std::pair{"semantics", "acquire_release"}}) {
                Json value = get(instruction, key);
                put(synchronization.get(), key, value ? clone(value) : string(fallback));
            }
            put(synchronization.get(), "target", string(target));
            push(barriers.get(), std::move(synchronization));
        }
    }
    const bool has_barriers = count(barriers.get()) != 0;
    auto result = object();
    put(result.get(), "target", string(target));
    put(result.get(), "count", integer(count(operations.get())));
    put(result.get(), "memory_ops", std::move(operations));
    if (operation != "normalize_memory_model")
        put(result.get(), "barriers", std::move(barriers));
    if (operation == "lower_memory_ops") {
        auto lowered = run_backend(target, memory, result.get());
        auto synchronization = has_barriers ? run_backend(target, barrier, result.get()) : clone(nullptr);
        put(result.get(), "backend", std::move(lowered));
        put(result.get(), "barrier_backend", std::move(synchronization));
    }
    return result;
}

Value resource_bindings(Text operation, Json payload)
{
    if (operation != "normalize_resource_bindings" && operation != "validate_resource_bindings" &&
        operation != "lower_resource_bindings")
        return {};
    const auto source = data(payload);
    const auto config = get(source, "compute");
    const auto target = compute_target(payload, source);
    const auto &backend = backend_for(target);
    const auto requested = field({{payload, "bindings"}, {payload, "resources"},
                                  {config, "bindings"}, {config, "resources"}});
    auto bindings = array();
    auto diagnostics = array();
    std::set<std::pair<Int, Int>> seen;
    for (Json raw : items(requested)) {
        const Int index = count(bindings.get());
        const Int space = int_value(field({{raw, "space"}, {raw, "set"}}), 0, "space");
        const Int binding = int_value(field({{raw, "binding"}, {raw, "slot"}}), index, "binding");
        auto item = object();
        put(item.get(), "name", string(str(get(raw, "name"), "resource" + std::to_string(index))));
        put(item.get(), "kind", string(str(field({{raw, "kind"}, {raw, "type"}}), "buffer")));
        put(item.get(), "space", integer(space));
        put(item.get(), "binding", integer(binding));
        put(item.get(), "access", string(str(get(raw, "access"), "read_write")));
        put(item.get(), "target", string(target));
        put(item.get(), "model", string(backend.model));
        push(bindings.get(), std::move(item));
        if (operation != "normalize_resource_bindings" && !seen.emplace(space, binding).second) {
            auto diagnostic = object();
            put(diagnostic.get(), "severity", string("error"));
            put(diagnostic.get(), "code", string("duplicate-binding"));
            put(diagnostic.get(), "binding", integers(std::array{space, binding}));
            push(diagnostics.get(), std::move(diagnostic));
        }
    }
    auto result = object();
    put(result.get(), "target", string(target));
    put(result.get(), "count", integer(count(bindings.get())));
    put(result.get(), "bindings", std::move(bindings));
    put(result.get(), "resource_model", string(backend.model));
    if (operation != "normalize_resource_bindings") {
        put(result.get(), "valid", boolean(count(diagnostics.get()) == 0));
        put(result.get(), "diagnostics", std::move(diagnostics));
    }
    if (operation == "lower_resource_bindings")
        put(result.get(), "backend", run_backend(target, resources, nullptr));
    return result;
}

Value compute_ir(Text operation, Json payload)
{
    const auto source = data(payload);
    if (operation == "build_resource_model") {
        const auto config = field({{source, "compute"}, {payload, "compute"}});
        const auto threads = dims3(field({{payload, "threads_per_group"}, {config, "threads_per_group"}}), false);
        const Int wave = int_value(field({{payload, "wave_size"}, {config, "wave_size"}}), 32, "wave_size");
        const Int total = thread_count(threads);
        const Int shared = int_value(field({{payload, "shared_memory_bytes"}, {config, "shared_memory_bytes"}}),
                                     0, "shared_memory_bytes");
        auto result = object();
        put(result.get(), "threads_per_group", integers(threads));
        put(result.get(), "total_threads", integer(total));
        put(result.get(), "wave_size", integer(wave));
        put(result.get(), "waves_per_group", integer(ceiling_divide(total, wave)));
        put(result.get(), "shared_memory_bytes", integer(shared));
        return result;
    }
    if (operation != "normalize_compute_ir" && operation != "annotate_address_spaces" &&
        operation != "lower_simt" && operation != "bridge_compute_backend")
        return {};
    const auto target = target_key(str(field({{payload, "target"}, {source, "target"}, {source, "backend"}}), "spirv"));
    auto normalized = module(source);
    auto config = record(get(source, "compute"));
    set_default(config.get(), "target", string(target));
    const auto dimensions = get(payload, "dimensions");
    if (!get(config.get(), "dimensions"))
        put(config.get(), "dimensions", dimensions ? values(dimensions) : integers(std::array{1, 1, 1}));
    set_default(config.get(), "address_spaces", strings({"global", "workgroup", "private", "constant", "resource"}));
    set_default(config.get(), "execution", string("simt"));
    put(normalized.get(), "compute", std::move(config));
    put(normalized.get(), "target", string(target));

    const bool lower_instructions = operation == "lower_simt" || operation == "bridge_compute_backend";
    if (operation != "normalize_compute_ir") {
        Text prefix = target;
        if (prefix == "spirv") prefix = "spv";
        if (prefix == "directx") prefix = "dxil";
        if (prefix == "gcn") prefix = "amdgpu";
        if (prefix == "nvptx") prefix = "ptx";
        auto functions = array();
        for (Json raw_function : items(get(source, "functions"))) {
            auto function = record(raw_function);
            auto blocks = array();
            for (Json raw_block : items(get(raw_function, "blocks"))) {
                auto block = record(raw_block);
                auto instructions = array();
                for (Json raw_instruction : items(get(raw_block, "instructions"))) {
                    auto instruction = record(raw_instruction);
                    const auto op = opcode(raw_instruction, "nop");
                    if (memory_opcode(op))
                        put(instruction.get(), "address_space", string(address_space(raw_instruction, true)));
                    if (lower_instructions) {
                        put(instruction.get(), "target", string(target));
                        put(instruction.get(), "simt", boolean(true));
                        if (op == "barrier" || op == "workgroup_barrier")
                            put(instruction.get(), "op", string(std::string(prefix) + ".barrier"));
                        else if (op == "lane_id" || op == "thread_id" || op == "group_id" || op == "subgroup_id")
                            put(instruction.get(), "op", string(std::string(prefix) + "." + op));
                        else if (op == "load" || op == "store" || op == "atomic")
                            put(instruction.get(), "op", string(std::string(prefix) + "." + op + "." +
                                                                address_space(instruction.get(), true)));
                    }
                    push(instructions.get(), std::move(instruction));
                }
                put(block.get(), "instructions", std::move(instructions));
                push(blocks.get(), std::move(block));
            }
            put(function.get(), "blocks", std::move(blocks));
            push(functions.get(), std::move(function));
        }
        put(normalized.get(), "functions", std::move(functions));
    }
    auto result = object();
    put(result.get(), "module", std::move(normalized));
    if (operation != "annotate_address_spaces")
        put(result.get(), "target", string(target));
    if (operation != "bridge_compute_backend")
        return result;

    auto bridged = object();
    put(bridged.get(), "target", string(target));
    put(bridged.get(), "lowered", std::move(result));
    Text canonical = target;
    if (target == "spv") canonical = "spirv";
    if (target == "dxil" || target == "dxbc") canonical = "directx";
    if (target == "gcn") canonical = "amdgpu";
    if (target == "ptx" || target == "cuda") canonical = "nvptx";
    for (const auto &backend : backends)
        if (backend.name == canonical) {
            const auto selected = str(get(payload, "backend_operation"), backend.operations.front());
            put(bridged.get(), "backend", run_backend(backend, selected, nullptr));
            return bridged;
        }
    auto diagnostics = array();
    auto diagnostic = object();
    put(diagnostic.get(), "severity", string("warning"));
    put(diagnostic.get(), "message", string("no compute backend for " + target));
    push(diagnostics.get(), std::move(diagnostic));
    put(bridged.get(), "diagnostics", std::move(diagnostics));
    put(bridged.get(), "backend", clone(nullptr));
    return bridged;
}

Value artifact_bridge(Text operation, Json payload)
{
    if (operation != "select_binformat_backend" && operation != "plan_compute_artifact" &&
        operation != "lower_compute_artifact")
        return {};
    const auto target = compute_target(payload, data(payload));
    const auto &backend = backend_for(target);
    auto result = object();
    put(result.get(), "target", string(target));
    put(result.get(), "binformat", string(binformat(backend)));
    put(result.get(), "artifact", string(backend.artifact));
    if (operation == "select_binformat_backend")
        return result;

    auto sections = array();
    auto defaults = strings({".text", ".rodata"});
    const auto requested = get(payload, "sections");
    std::set<std::string> names;
    for (Json item : items(requested ? requested : defaults.get())) {
        const auto name = str(item);
        auto section = object();
        put(section.get(), "name", string(name));
        put(section.get(), "kind", string(name == ".text" ? "code" : "data"));
        push(sections.get(), std::move(section));
        names.insert(name);
    }
    put(result.get(), "entry", string(str(get(payload, "entry"), "main")));
    put(result.get(), "sections", std::move(sections));
    if (operation == "lower_compute_artifact") {
        auto plan = object();
        auto output = array();
        const auto append = [&](Text name, Text flags) {
            auto section = object();
            put(section.get(), "name", string(name));
            put(section.get(), "flags", string(flags));
            push(output.get(), std::move(section));
        };
        for (Json item : items(get(result.get(), "sections")))
            append(text(get(item, "name")), "alloc");
        if (target == "amdgpu")
            for (const auto *name : {".text", ".rodata", ".data", ".bss", ".note", ".note.GNU-stack", ".rela.text", ".rodata"})
                if (!names.contains(name))
                    append(name, Text(name) == ".bss" ? "alloc+write+nobits" : "alloc");
        put(plan.get(), "count", integer(count(output.get())));
        put(plan.get(), "sections", std::move(output));
        put(plan.get(), "format", string(backend.container));
        put(plan.get(), "alignment", integer(8));
        put(result.get(), "backend", run_backend(target, lower, nullptr));
        put(result.get(), "binformat", success("plan_sections", std::move(plan)));
    }
    return result;
}

Value register_range(Text prefix, int count, bool pairs = false)
{
    auto result = array();
    for (int i = 0; i < count; i += pairs ? 2 : 1) {
        std::string name = std::string(prefix) + std::to_string(i);
        if (pairs)
            name += ":" + std::string(prefix) + std::to_string(i + 1);
        push(result.get(), string(name));
    }
    return result;
}

Value compute_architecture(Text target)
{
    auto result = object();
    auto registers = object();
    auto classes = object();
    auto abi = object();
    put(result.get(), "word_bits", integer(32));
    put(result.get(), "address_bits", integer(64));
    put(result.get(), "endianness", string("little"));
    put(result.get(), "instruction_alignment", integer(4));
    const bool native = target == "nvptx" || target == "amdgpu";
    put(result.get(), "stack_growth", string(native ? "down" : "none"));
    put(abi.get(), "stack_alignment", integer(native ? 16 : 4));
    const auto put_strings = [](mlvm_k_value *object, Text key, std::initializer_list<Text> values) {
        put(object, key, strings(values));
    };
    if (target == "amdgpu") {
        put(result.get(), "isa", string("AMD GCN/RDNA GPU ISA"));
        put(result.get(), "instruction_bits", integers(std::array{32, 64}));
        put(registers.get(), "sgpr", register_range("sgpr", 106));
        put(registers.get(), "vgpr", register_range("vgpr", 256));
        put(registers.get(), "agpr", register_range("agpr", 256));
        put_strings(registers.get(), "special", {"exec", "vcc", "scc", "m0", "flat_scratch", "xnack_mask", "lds_direct"});
        put(classes.get(), "SGPR_32", register_range("sgpr", 106));
        put(classes.get(), "SGPR_64", register_range("sgpr", 106, true));
        put(classes.get(), "VGPR_32", register_range("vgpr", 256));
        put(classes.get(), "AGPR_32", register_range("agpr", 256));
        put_strings(classes.get(), "EXEC", {"exec"});
        put_strings(classes.get(), "VCC", {"vcc"});
        put_strings(classes.get(), "LDS", {"lds_direct"});
        put(abi.get(), "name", string("AMDGPU HSA kernel ABI"));
        put(abi.get(), "args", register_range("sgpr", 16));
        put(abi.get(), "returns", array());
        put(abi.get(), "caller_saved", register_range("vgpr", 256));
        put(abi.get(), "callee_saved", array());
        put(abi.get(), "kernel_descriptor", string(".rodata kernel descriptor"));
        put(abi.get(), "workitem_id", register_range("vgpr", 3));
        put(abi.get(), "queue_ptr", string("sgpr0:sgpr1"));
        put(abi.get(), "kernarg_segment_ptr", string("sgpr4:sgpr5"));
        put(abi.get(), "wavefront_size", integers(std::array{32, 64}));
        put_strings(result.get(), "extensions", {"GCN", "RDNA", "CDNA", "wave32", "wave64", "flat-addressing",
            "DS/LDS", "buffer ops", "image ops", "MFMA", "WMMA", "XNACK", "SRAMECC", "s_waitcnt", "amdhsa metadata"});
        put_strings(result.get(), "encodings", {"SOP1", "SOP2", "SOPK", "VOP1", "VOP2", "VOP3", "SMEM", "MUBUF", "DS", "FLAT"});
        put_strings(result.get(), "target_triples", {"amdgcn-amd-amdhsa", "amdgcn-unknown-amdhsa"});
        put(result.get(), "llvm_target", string("amdgcn"));
        put(result.get(), "object_format", string("ELF64 HSA code object"));
        put(result.get(), "object_suffix", string(".hsaco"));
        put_strings(result.get(), "calling_conventions", {"AMDGPU-HSA-kernel", "AMDGPU-AMDHSA-device"});
    } else if (target == "directx") {
        put(result.get(), "isa", string("DirectX DXIL/DXBC shader IR"));
        put(result.get(), "instruction_bits", string("LLVM bitcode records"));
        put_strings(registers.get(), "virtual", {"value"});
        put_strings(registers.get(), "resource", {"cbv", "srv", "uav", "sampler"});
        put_strings(registers.get(), "system", {"thread_id", "group_id", "lane_id", "wave_mask"});
        put_strings(registers.get(), "value_types", {"i1", "i16", "i32", "i64", "f16", "f32", "f64", "vector"});
        put_strings(classes.get(), "VALUE", {"value"});
        put_strings(classes.get(), "PRED", {"i1"});
        put(classes.get(), "RESOURCE", clone(get(registers.get(), "resource")));
        put_strings(classes.get(), "WAVE", {"lane_id", "wave_mask"});
        put(abi.get(), "name", string("DXIL shader signature"));
        put(abi.get(), "args", string("semantic/register-bound inputs"));
        put(abi.get(), "returns", string("semantic/register-bound outputs"));
        put_strings(abi.get(), "entry_points", {"cs", "vs", "ps", "lib"});
        put_strings(abi.get(), "resource_spaces", {"space0", "spaceN"});
        put(abi.get(), "thread_id_builtin", string("SV_DispatchThreadID"));
        put(abi.get(), "group_id_builtin", string("SV_GroupID"));
        put_strings(result.get(), "extensions", {"Shader Model 6", "wave-ops", "16-bit types", "typed UAV loads",
            "raytracing", "mesh shaders", "amplification shaders", "work graphs", "native low precision", "DXR", "DXIL library"});
        put_strings(result.get(), "encodings", {"DXBC container", "DXIL bitcode", "shader signatures", "root-signature metadata"});
        put_strings(result.get(), "target_triples", {"dxil-unknown-shadermodel6.0", "dxil-unknown-shadermodel6.8"});
        put(result.get(), "llvm_target", string("directx"));
        put(result.get(), "object_format", string("DXBC/DXIL"));
        put(result.get(), "object_suffix", string(".dxil"));
        put_strings(result.get(), "calling_conventions", {"DXIL signature layout"});
    } else if (target == "nvptx") {
        put(result.get(), "isa", string("NVIDIA PTX virtual GPU ISA"));
        put(result.get(), "instruction_bits", string("textual PTX directives"));
        put_strings(registers.get(), "virtual", {"b", "u16", "u32", "u64", "f16", "f32", "f64", "pred"});
        put(registers.get(), "predicate", register_range("p", 8));
        put_strings(registers.get(), "special", {"tid", "ntid", "ctaid", "nctaid", "warpid", "laneid", "clock"});
        put(classes.get(), "PRED", register_range("p", 8));
        put_strings(classes.get(), "B32", {"u32", "f32"});
        put_strings(classes.get(), "B64", {"u64", "f64"});
        put_strings(classes.get(), "VECTOR", {"v2", "v4"});
        put_strings(classes.get(), "SPECIAL", {"tid", "ctaid", "laneid"});
        put(abi.get(), "name", string("NVPTX kernel parameter ABI"));
        put(abi.get(), "args", string("param address space"));
        put(abi.get(), "returns", string("return param space"));
        put(abi.get(), "caller_saved", register_range("p", 8));
        put(abi.get(), "callee_saved", array());
        put(abi.get(), "warp_size", integer(32));
        put(abi.get(), "thread_id_builtin", string("%tid"));
        put(abi.get(), "block_id_builtin", string("%ctaid"));
        put_strings(result.get(), "extensions", {"sm_50", "sm_70", "sm_80", "sm_90", "bar.sync", "vote", "shfl", "wmma",
            "mma", "cp.async", "global/shared/local/const spaces", "texture/surface", "cluster", "tensor-map"});
        put_strings(result.get(), "encodings", {"PTX text", "directives", "state spaces", "SASS via ptxas"});
        put_strings(result.get(), "target_triples", {"nvptx64-nvidia-cuda", "nvptx-nvidia-cuda"});
        put(result.get(), "llvm_target", string("nvptx64"));
        put(result.get(), "object_format", string("PTX/cubin/fatbin"));
        put(result.get(), "object_suffix", string(".ptx"));
        put_strings(result.get(), "calling_conventions", {"NVPTX-kernel", "NVPTX-device"});
    } else {
        put(result.get(), "isa", string("SPIR-V compute and graphics IR"));
        put(result.get(), "instruction_bits", string("32-bit words"));
        put_strings(registers.get(), "ids", {"ssa-id"});
        put_strings(registers.get(), "value_types", {"void", "bool", "int", "float", "vector", "matrix", "pointer", "image", "sampler"});
        put_strings(registers.get(), "special", {"builtins", "execution_model", "memory_model"});
        put_strings(classes.get(), "ID", {"ssa-id"});
        put_strings(classes.get(), "PRED", {"bool"});
        put_strings(classes.get(), "PTR", {"pointer"});
        put_strings(classes.get(), "COMPOSITE", {"vector", "matrix"});
        put_strings(classes.get(), "RESOURCE", {"image", "sampler"});
        put(abi.get(), "name", string("SPIR-V logical layout"));
        put(abi.get(), "args", string("OpFunctionParameter ids"));
        put(abi.get(), "returns", string("OpReturnValue id"));
        put_strings(abi.get(), "memory_model", {"Logical GLSL450", "VulkanKHR"});
        put_strings(abi.get(), "entry_points", {"GLCompute", "Kernel"});
        put(abi.get(), "workgroup_builtin", string("WorkgroupId"));
        put(abi.get(), "subgroup_builtin", string("SubgroupId"));
        put_strings(result.get(), "extensions", {"Shader", "Kernel", "Addresses", "Linkage", "Int8", "Int16", "Int64",
            "Float16", "Float64", "Vector16", "VariablePointers", "GroupNonUniform", "CooperativeMatrixKHR",
            "RayTracingKHR", "VulkanMemoryModelKHR"});
        put_strings(result.get(), "encodings", {"magic+version+generator+bound+schema", "word-count/opcode", "literal strings", "ids"});
        put_strings(result.get(), "target_triples", {"spirv32-unknown-vulkan", "spirv64-unknown-vulkan", "spirv32-unknown-opencl"});
        put(result.get(), "llvm_target", string("spirv"));
        put(result.get(), "object_format", string("SPIR-V module"));
        put(result.get(), "object_suffix", string(".spv"));
        put_strings(result.get(), "calling_conventions", {"SPIR-V logical layout"});
    }
    put(result.get(), "registers", std::move(registers));
    put(result.get(), "register_classes", std::move(classes));
    put(result.get(), "abi", std::move(abi));
    return result;
}

Value backend_relay(Text operation, Json payload, Json options)
{
    if (operation == "list_compute_backends") {
        auto result = object();
        auto entries = array();
        for (const auto &backend : backends)
            push(entries.get(), backend_descriptor(backend));
        put(result.get(), "backends", std::move(entries));
        return result;
    }
    if (operation != "dispatch_compute_backend" && operation != "probe_compute_backend")
        return {};
    const auto target = compute_target(payload, data(payload));
    const auto &backend = backend_for(target);
    auto result = object();
    put(result.get(), "target", string(target));
    if (operation == "probe_compute_backend") {
        auto advertisement = object();
        put(advertisement.get(), "name", string("bekern.arch." + target + "_compute"));
        put(advertisement.get(), "version", string("1.0.0"));
        auto capabilities = object();
        put(capabilities.get(), "operations", backend_operations(backend));
        put(capabilities.get(), "input_types", strings({"compute_ir", backend.input}));
        put(capabilities.get(), "output_types", strings({backend.backend_output}));
        put(advertisement.get(), "capabilities", std::move(capabilities));
        auto resource_requirements = object();
        put(resource_requirements.get(), "memory_mb", integer(64));
        put(resource_requirements.get(), "compute_intensity", string("medium"));
        put(advertisement.get(), "resources", std::move(resource_requirements));
        put(advertisement.get(), "endpoints", object());
        auto metadata = object();
        put(metadata.get(), "layer", string("bekern"));
        put(metadata.get(), "category", string("arch"));
        put(metadata.get(), "stage", string("backend"));
        put(metadata.get(), "operations", backend_operations(backend));
        auto contract = object();
        put(contract.get(), "algorithm", string(target + " compute"));
        put(contract.get(), "family", string(target));
        put(contract.get(), "complexity", string("O(n)"));
        put(contract.get(), "deterministic", boolean(true));
        auto contracts = object();
        for (Text op : backend.operations) {
            auto item = object();
            put(item.get(), "name", string(op));
            put(item.get(), "pure", boolean(true));
            put(item.get(), "failure", string("diagnostics"));
            put(contracts.get(), op, std::move(item));
        }
        put(contract.get(), "operation_contracts", std::move(contracts));
        put(contract.get(), "invariants", strings({"machine IR remains well-formed",
                                                    "register and calling-convention constraints are preserved"}));
        put(metadata.get(), "contract", std::move(contract));
        put(metadata.get(), "architecture", compute_architecture(target));
        put(advertisement.get(), "metadata", std::move(metadata));
        put(result.get(), "backend", backend_descriptor(backend));
        put(result.get(), "operations", backend_operations(backend));
        put(result.get(), "advertisement", std::move(advertisement));
        return result;
    }

    const auto kind = str(field({{payload, "backend_kind"}, {options, "backend_kind"}}), "lower");
    const auto entry = std::ranges::find(kinds, kind);
    const auto index = entry == kinds.end() ? 0 : static_cast<size_t>(entry - kinds.begin());
    const auto op = str(field({{payload, "backend_operation"}, {options, "backend_operation"}}),
                        backend.operations[backend.routing[index]]);
    put(result.get(), "operation", string(op));
    put(result.get(), "backend", run_backend(backend, op, payload));
    return result;
}

Value perf_profile(Text operation, Json payload)
{
    const auto source = data(payload);
    if (operation == "annotate_hot_paths") {
        auto normalized = module(source);
        const auto weights = field({{payload, "weights"}, {source, "weights"}});
        const double threshold = real_value(get(payload, "threshold"), 1, "threshold");
        std::set<Text> selected;
        if (mapping(weights)) {
            for (size_t i = 0; i < weights->as.object.len; ++i)
                if (real_value(weights->as.object.values[i], 0, "weight") >= threshold)
                    selected.emplace(weights->as.object.keys[i]);
        } else if (weights && weights->kind != MLVM_K_NULL && real_value(weights, 0, "weight") >= threshold) {
            selected.emplace("data");
        }
        auto hot = array();
        for (Text name : selected)
            push(hot.get(), string(name));
        put(normalized.get(), "hot_blocks", clone(hot.get()));
        auto result = object();
        put(result.get(), "module", std::move(normalized));
        put(result.get(), "hot_blocks", std::move(hot));
        return result;
    }
    if (operation != "profile_il" && operation != "estimate_costs")
        return {};

    Int total = 0;
    std::map<std::string, Int> op_counts;
    auto blocks = object();
    for (Json function : items(get(source, "functions")))
        for (Json block : items(get(function, "blocks"))) {
            const auto instructions = items(get(block, "instructions"));
            put(blocks.get(), str(get(block, "name"), "entry"), integer(static_cast<Int>(instructions.size())));
            for (Json instruction : instructions)
                ++op_counts[opcode(instruction, "nop")];
            total += static_cast<Int>(instructions.size());
        }
    auto opcodes = object();
    for (const auto &[opcode, count] : op_counts)
        put(opcodes.get(), opcode, integer(count));
    auto result = object();
    put(result.get(), "opcodes", std::move(opcodes));
    if (operation == "estimate_costs") {
        constexpr std::pair<Text, Int> costs[]{{"load", 3}, {"store", 3}, {"call", 10},
                                               {"mul", 3}, {"div", 12}, {"branch", 2}};
        auto model = object();
        for (auto [op, cost] : costs) {
            put(model.get(), op, integer(cost));
            if (const auto entry = op_counts.find(std::string(op)); entry != op_counts.end())
                total += entry->second * (cost - 1);
        }
        put(result.get(), "estimated_cycles", integer(total));
        put(result.get(), "model", std::move(model));
        return result;
    }
    put(result.get(), "instructions", integer(total));
    put(result.get(), "blocks", std::move(blocks));
    auto trace = object();
    put(trace.get(), "valid", boolean(true));
    put(trace.get(), "type", string("dict"));
    put(result.get(), "langsys_trace", success("validate_input", std::move(trace)));
    auto model = object();
    put(model.get(), "valid", boolean(true));
    put(model.get(), "count", integer(static_cast<Int>(op_counts.size())));
    put(result.get(), "bekern_resources", success("validate_input", std::move(model)));
    return result;
}

bool equal(Json left, Json right)
{
    if (left->kind != right->kind) {
        const auto numeric = [](Json value) {
            return value->kind == MLVM_K_INTEGER || value->kind == MLVM_K_BOOL || value->kind == MLVM_K_NUMBER;
        };
        if (!numeric(left) || !numeric(right))
            return false;
        const auto number = [](Json value) -> long double {
            if (value->kind == MLVM_K_INTEGER)
                return value->as.integer;
            if (value->kind == MLVM_K_BOOL)
                return value->as.boolean;
            return value->as.number;
        };
        return number(left) == number(right);
    }
    switch (left->kind) {
    case MLVM_K_NULL: return true;
    case MLVM_K_BOOL: return left->as.boolean == right->as.boolean;
    case MLVM_K_INTEGER: return left->as.integer == right->as.integer;
    case MLVM_K_NUMBER: return left->as.number == right->as.number;
    case MLVM_K_STRING: return text(left) == text(right);
    case MLVM_K_ARRAY:
        if (count(left) != count(right))
            return false;
        for (size_t i = 0; i < left->as.array.len; ++i)
            if (!equal(left->as.array.items[i], right->as.array.items[i]))
                return false;
        return true;
    case MLVM_K_OBJECT:
        if (left->as.object.len != right->as.object.len)
            return false;
        for (size_t i = 0; i < left->as.object.len; ++i) {
            Json item = get(right, left->as.object.keys[i]);
            if (!item || !equal(left->as.object.values[i], item))
                return false;
        }
        return true;
    }
    return false;
}

std::vector<Json> machine_items(Json value, Text key)
{
    if (value && !sequence(value))
        throw std::invalid_argument("'" + std::string(key) + "' must be a sequence");
    return items(value);
}

std::vector<Json> machine_instructions(Json source)
{
    for (Text key : {"instructions", "ops", "machine_ir", "ir"})
        if (Json value = get(source, key))
            return machine_items(value, key);
    return {};
}

struct Instruction {
    std::string opcode;
    Value args;
    Value properties;
};

Instruction machine_instruction(Json instruction)
{
    auto args = array();
    if (mapping(instruction)) {
        Json operands = field({{instruction, "args"}, {instruction, "operands"}});
        if (operands && !sequence(operands) && !mapping(operands) && operands->kind != MLVM_K_STRING)
            throw std::invalid_argument("instruction operands must be iterable");
        if (operands && operands->kind == MLVM_K_STRING) {
            const auto operand_text = text(operands);
            for (size_t offset = 0; offset < operand_text.size();) {
                size_t next = offset + 1;
                while (next < operand_text.size() &&
                       (static_cast<unsigned char>(operand_text[next]) & 0xc0) == 0x80)
                    ++next;
                push(args.get(), string(operand_text.substr(offset, next - offset)));
                offset = next;
            }
        } else if (mapping(operands)) {
            for (size_t i = 0; i < operands->as.object.len; ++i)
                push(args.get(), string(operands->as.object.keys[i]));
        } else {
            args = values(operands);
        }
        return {str(field({{instruction, "opcode"}, {instruction, "op"}, {instruction, "name"}})),
                std::move(args), clone(instruction)};
    }
    if (!instruction || instruction->kind != MLVM_K_STRING)
        throw std::invalid_argument("instructions must contain strings or objects");

    constexpr Text whitespace = " \t\r\n\f\v";
    auto remaining = stripped(text(instruction));
    const auto op = remaining.substr(0, remaining.find_first_of(whitespace));
    remaining.remove_prefix(op.size());
    while (!(remaining = stripped(remaining)).empty()) {
        const auto token = remaining.substr(0, remaining.find_first_of(whitespace));
        push(args.get(), string(token));
        remaining.remove_prefix(token.size());
    }
    return {std::string(op), std::move(args), object()};
}

Json operand_name(Json operand)
{
    if (operand->kind == MLVM_K_STRING) {
        const auto candidate = text(operand);
        for (Text prefix : {"%", "v", "tmp", "r", "x"})
            if (candidate.starts_with(prefix))
                return operand;
    }
    if (mapping(operand))
        for (Text key : {"value", "name", "virtual", "reg"})
            if (const auto name = get(operand, key); name && name->kind == MLVM_K_STRING)
                return name;
    return nullptr;
}

Value rewrite_copies(const std::vector<Json> &instructions)
{
    std::map<std::string, std::string, std::less<>> replacements;
    auto result = object();
    auto output = array();
    for (Json raw : instructions) {
        auto [opcode, args, properties] = machine_instruction(raw);
        auto rewritten = array();
        for (Json operand : items(args.get())) {
            if (operand->kind == MLVM_K_STRING) {
                if (auto match = replacements.find(text(operand)); match != replacements.end()) {
                    push(rewritten.get(), string(match->second));
                    continue;
                }
            }
            auto updated = clone(operand);
            for (Text key : {"value", "name", "virtual", "reg"}) {
                if (const auto name = get(operand, key); name && name->kind == MLVM_K_STRING)
                    if (auto match = replacements.find(text(name)); match != replacements.end())
                        put(updated.get(), key, string(match->second));
            }
            push(rewritten.get(), std::move(updated));
        }
        const auto operands = items(rewritten.get());
        if ((opcode == "copy" || opcode == "mov") && operands.size() >= 2) {
            const auto src = operand_name(operands[0]);
            const auto dst = operand_name(operands[1]);
            if (src && dst) {
                const auto name = text(dst);
                // Own the key; the removed copy's operand array is temporary.
                replacements.insert_or_assign(std::string(name), str(src));
                continue;
            }
        }
        put(properties.get(), "opcode", string(opcode));
        put(properties.get(), "args", std::move(rewritten));
        push(output.get(), std::move(properties));
    }
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "replaced", integer(static_cast<Int>(replacements.size())));
    return result;
}

Value instruction_selection(Text operation, Json source)
{
    try {
        const auto input = machine_instructions(source);
        auto result = object();
        if (operation == "tree_match" || operation == "select_instructions") {
            const Json rules = field({{source, "patterns"}, {source, "target_rules"}});
            if (rules && !mapping(rules))
                throw std::invalid_argument("patterns/target_rules must be a mapping");
            auto output = array();
            Int matched = 0;
            for (Json instruction : input) {
                Json selected = get(rules, machine_instruction(instruction).opcode);
                if (!selected)
                    selected = instruction;
                if (std::ranges::none_of(input, [&](Json item) { return equal(selected, item); }))
                    ++matched;
                push(output.get(), clone(selected));
            }
            put(result.get(), "count", integer(count(output.get())));
            put(result.get(), "instructions", std::move(output));
            put(result.get(), "matched", integer(matched));
        } else if (operation == "cover_optimally") {
            const Json grammar = field({{source, "tile_grammar"}, {source, "target_rules"}});
            const Json costs = get(source, "cost_model");
            if ((grammar && !mapping(grammar)) || (costs && !mapping(costs)))
                throw std::invalid_argument("tile grammar and cost model must be mappings");
            const auto nodes = get(source, "nodes") ? machine_items(get(source, "nodes"), "nodes") : input;
            auto cover = array();
            double total = 0;
            for (Json node : nodes) {
                const auto op = machine_instruction(node).opcode;
                Json rule = get(grammar, op);
                const auto spelling = str(rule, op);
                const double cost = real_value(field({{costs, spelling}, {costs, op}}), 1, "tile cost");
                auto tile = object();
                put(tile.get(), "node", integer(count(cover.get())));
                put(tile.get(), "rule", rule ? clone(rule) : string(op));
                put(tile.get(), "cost", owned(mlvm_k_number(cost)));
                push(cover.get(), std::move(tile));
                total += cost;
            }
            put(result.get(), "cover", std::move(cover));
            put(result.get(), "cost", owned(mlvm_k_number(total)));
        } else if (operation == "combine_ops") {
            const Json patterns = get(source, "patterns");
            auto output = array();
            Int combined = 0;
            for (size_t index = 0; index < input.size(); ++index) {
                if (index + 1 < input.size()) {
                    const auto left = machine_instruction(input[index]).opcode;
                    const auto right = machine_instruction(input[index + 1]).opcode;
                    const Json rule = left.find('+') != std::string::npos || right.find('+') != std::string::npos
                        ? nullptr : get(patterns, left + "+" + right);
                    Text fallback;
                    if (!patterns && left == "mul" && right == "add")
                        fallback = "madd";
                    if (!patterns && left == "cmp" && right == "branch")
                        fallback = "cmp_branch";
                    if ((rule && rule->kind != MLVM_K_NULL) || !fallback.empty()) {
                        auto fused = object();
                        put(fused.get(), "opcode", string(str(rule, fallback)));
                        auto from = array();
                        push(from.get(), clone(input[index]));
                        push(from.get(), clone(input[index + 1]));
                        put(fused.get(), "fused_from", std::move(from));
                        push(output.get(), std::move(fused));
                        ++combined;
                        ++index;
                        continue;
                    }
                }
                push(output.get(), clone(input[index]));
            }
            put(result.get(), "instructions", std::move(output));
            put(result.get(), "combined", integer(combined));
        } else {
            result = rewrite_copies(input);
        }
        return success(operation, std::move(result));
    } catch (const std::invalid_argument &error) {
        return backend_error(operation, "invalid-input", error.what());
    }
}

Value isel_suite(Text operation, Json payload)
{
    const auto source = data(payload);
    auto result = object();
    if (operation == "select_pipeline") {
        auto selected = instruction_selection("select_instructions", source);
        auto optimized = instruction_selection("apply_rules", get(selected.get(), "value"));
        auto combined = instruction_selection("combine_ops", get(optimized.get(), "value"));
        put(result.get(), "selected", std::move(selected));
        put(result.get(), "optimized", std::move(optimized));
        put(result.get(), "combined", std::move(combined));
    } else if (operation == "select_burs") {
        put(result.get(), "machine_ir", instruction_selection("tree_match", source));
    } else if (operation == "cover_dag") {
        put(result.get(), "cover", instruction_selection("cover_optimally", source));
    } else if (operation == "peephole") {
        put(result.get(), "machine_ir", instruction_selection("apply_rules", source));
    } else if (operation == "fuse_superinstructions") {
        put(result.get(), "machine_ir", instruction_selection("combine_ops", source));
    } else {
        return {};
    }
    return result;
}

Value module_instructions(Json source)
{
    auto result = array();
    for (Json raw : flattened(source)) {
        auto item = object();
        put(item.get(), "opcode", string(str(get(raw, "op"), "nop")));
        auto args = array();
        for (Json operand : items(get(raw, "operands")))
            push(args.get(), string(str(operand)));
        put(item.get(), "args", std::move(args));
        if (const auto name = get(raw, "result"); truth(name))
            put(item.get(), "defs", strings({str(name)}));
        push(result.get(), std::move(item));
    }
    return result;
}

struct RegisterUse {
    std::set<std::string> uses;
    std::set<std::string> defs;
};

void explicit_registers(std::set<std::string> &result, Json raw)
{
    if (!raw || raw->kind == MLVM_K_NULL)
        return;
    if (mapping(raw)) {
        for (size_t i = 0; i < raw->as.object.len; ++i)
            result.insert(raw->as.object.keys[i]);
        return;
    }
    if (!sequence(raw) && raw->kind != MLVM_K_STRING)
        throw std::invalid_argument("register uses and definitions must be iterable");
    for (Json item : items(raw))
        if (item->kind != MLVM_K_NULL)
            result.insert(str(item));
}

RegisterUse register_use(const Instruction &instruction)
{
    RegisterUse result;
    const auto properties = instruction.properties.get();
    explicit_registers(result.defs, field({{properties, "def"}, {properties, "defs"}}));
    explicit_registers(result.uses, field({{properties, "use"}, {properties, "uses"}}));
    const auto args = items(instruction.args.get());
    size_t first_use = 0;
    if (result.defs.empty() && !args.empty()) {
        const auto first = operand_name(args.front());
        const auto name = Text(instruction.opcode);
        const auto assigned = get(properties, "result");
        if (first && ((assigned && assigned->kind != MLVM_K_NULL) || name.starts_with("mov") ||
                      name.starts_with("copy") || name.starts_with("add") || name.starts_with("sub") ||
                      name.starts_with("mul") || name.starts_with("load") || name.starts_with("const"))) {
            result.defs.insert(str(first));
            first_use = 1;
        }
    }
    for (size_t i = first_use; i < args.size(); ++i)
        if (const auto name = operand_name(args[i]); name && !result.defs.contains(str(name)))
            result.uses.insert(str(name));
    return result;
}

Value schedule_operations(const std::vector<Json> &instructions)
{
    std::map<std::string, size_t> last_definition;
    std::vector<std::vector<size_t>> successors(instructions.size());
    std::vector<size_t> indegree(instructions.size());
    std::vector<size_t> order;
    for (size_t index = 0; index < instructions.size(); ++index) {
        const auto registers = register_use(machine_instruction(instructions[index]));
        std::set<size_t> parents;
        for (const auto &name : registers.uses)
            if (const auto it = last_definition.find(name); it != last_definition.end())
                parents.insert(it->second);
        for (const auto parent : parents)
            successors[parent].push_back(index);
        for (const auto &name : registers.defs)
            last_definition.insert_or_assign(name, index);
        indegree[index] = parents.size();
        if (parents.empty())
            order.push_back(index);
    }
    // The ready queue begins with every independent instruction, in source order.
    for (size_t i = 0; i < order.size(); ++i)
        for (size_t child : successors[order[i]])
            if (--indegree[child] == 0)
                order.push_back(child);

    auto output = array();
    for (const auto index : order)
        push(output.get(), clone(instructions[index]));
    auto result = object();
    put(result.get(), "order", integers(order));
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "diagnostics", array());
    return result;
}

Value schedule_hazards(const std::vector<Json> &instructions, Int latency, bool stalls)
{
    std::map<std::string, Int> last_definition;
    auto output = array();
    auto hazards = array();
    for (size_t index = 0; index < instructions.size(); ++index) {
        const auto position = static_cast<Int>(index);
        const auto registers = register_use(machine_instruction(instructions[index]));
        for (const auto &name : registers.uses) {
            const auto prior = last_definition.find(name);
            if (prior == last_definition.end() || position - prior->second > latency)
                continue;
            auto hazard = object();
            put(hazard.get(), "kind", string("RAW"));
            put(hazard.get(), "register", string(name));
            put(hazard.get(), "producer", integer(prior->second));
            put(hazard.get(), "consumer", integer(position));
            push(hazards.get(), std::move(hazard));
            if (stalls) {
                auto stall = object();
                put(stall.get(), "opcode", string("nop"));
                put(stall.get(), "reason", string("RAW"));
                push(output.get(), std::move(stall));
            }
        }
        for (const auto &name : registers.defs)
            last_definition.insert_or_assign(name, position);
        push(output.get(), clone(instructions[index]));
    }
    auto result = object();
    put(result.get(), "count", integer(count(hazards.get())));
    put(result.get(), "hazards", std::move(hazards));
    put(result.get(), "instructions", std::move(output));
    return result;
}

Value schedule_suite(Text operation, Json payload)
{
    Text name;
    Text backend_op;
    if (operation == "schedule_list") {
        name = "schedule";
        backend_op = "schedule_dag";
    } else if (operation == "prioritize_ready") {
        name = "ready";
        backend_op = "prioritize_ready_ops";
    } else if (operation == "schedule_modulo") {
        name = "modulo";
        backend_op = "compute_ii";
    } else if (operation == "detect_hazards") {
        name = "data_hazards";
        backend_op = "detect_data_hazards";
    } else if (operation == "insert_stalls") {
        name = "machine_ir";
        backend_op = "insert_stalls";
    } else if (operation == "emit_schedule") {
        name = "emitted";
        backend_op = "emit_schedule";
    } else {
        return {};
    }
    const auto source = data(payload);
    const auto setting = [&](Text key, Int fallback) {
        return int_value(field({{source, key}, {payload, key}}), fallback, key);
    };
    const Int latency = setting("latency", 1);
    const Int width = setting("issue_width", 1);
    const Int recurrence = setting("recurrence_ii", 1);
    // Validate the shared scheduling payload even when this operation does not unroll.
    setting("unroll_factor", 2);
    const auto explicit_instructions = get(source, "instructions");
    const auto normalized = truth(explicit_instructions) ? Value{} : module_instructions(source);
    const auto input = normalized ? normalized.get() : explicit_instructions;
    auto result = object();
    try {
        const auto instructions = machine_items(input, "instructions");
        Value value;
        if (operation == "schedule_modulo") {
            if (width <= 0)
                throw std::invalid_argument("issue_width must be positive");
            const Int resource = std::max<Int>(1, ceiling_divide(static_cast<Int>(instructions.size()), width));
            value = object();
            put(value.get(), "initiation_interval", integer(std::max(resource, recurrence)));
            put(value.get(), "instructions", clone(input));
            put(value.get(), "resource_ii", integer(resource));
            put(value.get(), "recurrence_ii", integer(recurrence));
        } else if (operation == "detect_hazards" || operation == "insert_stalls") {
            value = schedule_hazards(instructions, latency, operation == "insert_stalls");
            if (operation == "detect_hazards")
                put(result.get(), "structural_hazards", success("detect_structural_hazards", clone(value.get())));
        } else {
            value = schedule_operations(instructions);
        }
        put(result.get(), name, success(backend_op, std::move(value)));
    } catch (const std::invalid_argument &error) {
        put(result.get(), name, backend_error(backend_op, "invalid-input", error.what()));
        if (operation == "detect_hazards")
            put(result.get(), "structural_hazards", backend_error("detect_structural_hazards", "invalid-input", error.what()));
    }
    return result;
}

struct LayoutBlock {
    std::string name;
    std::vector<std::string> successors;
    double frequency;
    Json condition;
};

Value layout_block(const LayoutBlock &block)
{
    auto result = object();
    put(result.get(), "name", string(block.name));
    put(result.get(), "frequency", owned(mlvm_k_number(block.frequency)));
    auto successors = array();
    for (const auto &name : block.successors)
        push(successors.get(), string(name));
    put(result.get(), "successors", std::move(successors));
    if (block.condition)
        put(result.get(), "condition_literal", clone(block.condition));
    return result;
}

Value layout_peephole(Text operation, Json payload)
{
    const auto source = data(payload);
    auto result = object();
    if (operation == "eliminate_machine_cse") {
        const auto instructions = module_instructions(source);
        put(result.get(), "machine_ir", success("replace_cse", rewrite_copies(items(instructions.get()))));
        return result;
    }
    if (operation != "place_blocks" && operation != "duplicate_tails" && operation != "split_hot_cold" &&
        operation != "fold_branches" && operation != "eliminate_unreachable")
        return {};

    std::vector<LayoutBlock> blocks;
    std::string entry;
    const bool direct = sequence(get(source, "blocks"));
    const auto append = [&](Json raw) {
        const auto name = str(get(raw, "name"), "block" + std::to_string(blocks.size()));
        const auto weight = direct ? get(raw, "weight") : get(get(source, "weights"), str(get(raw, "name")));
        const auto frequency = get(raw, "frequency");
        LayoutBlock block{name, {}, real_value(frequency ? frequency : weight, 1, "frequency"), nullptr};
        for (Json successor : items(get(raw, "successors")))
            block.successors.push_back(str(successor));
        if (direct && (operation == "fold_branches" || operation == "eliminate_unreachable")) {
            const auto condition = field({{raw, "condition_literal"}, {raw, "condition"}});
            if (condition && condition->kind != MLVM_K_NULL && name == str(get(raw, "name")))
                block.condition = condition;
        }
        blocks.push_back(std::move(block));
    };
    if (direct) {
        for (Json raw : items(get(source, "blocks")))
            append(raw);
        if (const auto requested = get(source, "entry"); truth(requested))
            entry = str(requested);
    } else {
        bool first = true;
        for (Json function : items(get(source, "functions"))) {
            for (Json block : items(get(function, "blocks")))
                append(block);
            if (first) {
                const auto requested = get(function, "entry");
                entry = truth(requested) ? str(requested) : "entry";
                first = false;
            }
        }
    }
    const double threshold = real_value(get(payload, "cold_threshold"), 0.01, "cold_threshold");
    if (operation == "place_blocks") {
        auto placed = object();
        auto ordered = array();
        auto fallthroughs = array();
        if (!blocks.empty()) {
            std::map<std::string, const LayoutBlock *> remaining;
            for (const auto &block : blocks)
                remaining.insert_or_assign(block.name, &block);
            auto next = remaining.find(entry.empty() ? blocks.front().name : entry);
            const LayoutBlock *current = next == remaining.end() ? &blocks.front() : next->second;
            if (next != remaining.end())
                remaining.erase(next);
            push(ordered.get(), layout_block(*current));
            while (!remaining.empty()) {
                for (const auto &successor : current->successors) {
                    next = remaining.find(successor);
                    if (next != remaining.end())
                        break;
                }
                if (current->successors.empty() || next == remaining.end()) {
                    next = std::ranges::max_element(remaining, [](const auto &left, const auto &right) {
                        if (left.second->frequency == right.second->frequency)
                            return left.first < right.first;
                        return left.second->frequency < right.second->frequency;
                    });
                }
                if (std::ranges::find(current->successors, next->first) != current->successors.end())
                    push(fallthroughs.get(), strings({current->name, next->first}));
                current = next->second;
                remaining.erase(next);
                push(ordered.get(), layout_block(*current));
            }
        }
        put(placed.get(), "blocks", std::move(ordered));
        put(placed.get(), "fallthroughs", std::move(fallthroughs));
        put(result.get(), "placement", success("reorder_basic_blocks", clone(placed.get())));
        put(result.get(), "fallthrough", success("compute_fallthrough", std::move(placed)));
    } else if (operation == "duplicate_tails") {
        std::map<std::string, std::vector<Text>> predecessors;
        auto output = array();
        for (const auto &block : blocks) {
            push(output.get(), layout_block(block));
            for (const auto &successor : block.successors)
                predecessors[successor].push_back(block.name);
        }
        auto tails = object();
        for (const auto &[name, previous] : predecessors)
            if (previous.size() > 1) {
                auto duplicates = array();
                for (Text block : previous)
                    push(duplicates.get(), string(block));
                put(tails.get(), name, std::move(duplicates));
            }
        auto value = object();
        put(value.get(), "blocks", std::move(output));
        put(value.get(), "tails", std::move(tails));
        put(value.get(), "duplicated", array());
        put(result.get(), "tails", success("find_tails", std::move(value)));
    } else if (operation == "split_hot_cold") {
        auto hot = array();
        auto cold = array();
        for (const auto &block : blocks)
            push((block.frequency < threshold ? cold : hot).get(), layout_block(block));
        auto value = object();
        put(value.get(), "hot", std::move(hot));
        put(value.get(), "cold", std::move(cold));
        put(value.get(), "threshold", owned(mlvm_k_number(threshold)));
        put(result.get(), "partition", success("hot_cold_split", std::move(value)));
    } else {
        const bool fold = operation == "fold_branches";
        const Text backend_op = fold ? "fold_branch" : "eliminate_unreachable";
        if (blocks.empty())
            throw std::invalid_argument("branch layout requires at least one block");
        std::map<Text, std::vector<const LayoutBlock *>> by_name;
        for (auto &block : blocks) {
            if (fold && block.successors.size() == 2 && block.condition)
                block.successors = {block.successors[truth(block.condition) ? 0u : 1u]};
            by_name[block.name].push_back(&block);
        }
        std::vector<Text> pending{by_name.contains("entry") ? Text("entry") : Text(blocks.front().name)};
        std::set<Text> reachable{pending.front()};
        while (!pending.empty()) {
            const Text current = pending.back();
            pending.pop_back();
            for (const auto *block : by_name[current])
                for (const auto &successor : block->successors)
                    if (reachable.insert(successor).second)
                        pending.push_back(successor);
        }
        auto output = array();
        for (const auto &block : blocks)
            if (fold || reachable.contains(block.name))
                push(output.get(), layout_block(block));
        auto names = array();
        for (const auto name : reachable)
            push(names.get(), string(name));
        auto value = object();
        put(value.get(), "count", integer(count(output.get())));
        put(value.get(), "blocks", std::move(output));
        put(value.get(), "reachable", std::move(names));
        put(result.get(), "machine_ir", success(backend_op, std::move(value)));
    }
    return result;
}

} // namespace

Value compute(Text kernel, Text operation, Json payload, Json options)
{
    if (kernel == "ilkern.compute.launch_geometry")
        return launch_geometry(operation, payload);
    if (kernel == "ilkern.compute.memory_model")
        return memory_model(operation, payload);
    if (kernel == "ilkern.compute.resource_bindings")
        return resource_bindings(operation, payload);
    if (kernel == "ilkern.compute.compute_ir")
        return compute_ir(operation, payload);
    if (kernel == "ilkern.compute.artifact_bridge")
        return artifact_bridge(operation, payload);
    if (kernel == "ilkern.compute.backend_relay")
        return backend_relay(operation, payload, options);
    if (kernel == "ilkern.backend.perf_profile")
        return perf_profile(operation, payload);
    if (kernel == "ilkern.backend.isel_suite")
        return isel_suite(operation, payload);
    if (kernel == "ilkern.backend.schedule_suite")
        return schedule_suite(operation, payload);
    if (kernel == "ilkern.backend.layout_peephole")
        return layout_peephole(operation, payload);
    return {};
}

} // namespace mlvm::ilkern::detail
