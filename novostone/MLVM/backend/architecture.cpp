#include "detail.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <utility>

namespace mlvm::bekern::detail {
namespace {

using Json = const mlvm_k_value *;
using Text = std::string_view;
using Int = long long;
using Bytes = std::vector<unsigned char>;
constexpr auto int_max = std::numeric_limits<Int>::max();

bool one_of(Text value, std::initializer_list<Text> choices)
{
    return std::find(choices.begin(), choices.end(), value) != choices.end();
}

bool is(Json value, mlvm_k_kind kind)
{
    return value && value->kind == kind;
}

Json field(Json value, Text key, Json fallback = nullptr)
{
    auto found = get(value, key);
    return found ? found : fallback;
}

std::vector<Json> sequence(Json value)
{
    return is(value, MLVM_K_ARRAY) ? items(value) : std::vector<Json>{};
}

std::vector<Json> require_sequence(Json value, Text key)
{
    if (value && !is(value, MLVM_K_ARRAY))
        throw std::invalid_argument(std::string(key) + " must be a sequence");
    return sequence(value);
}

std::string repr(Json value)
{
    if (!value || is(value, MLVM_K_NULL))
        return "None";
    if (is(value, MLVM_K_BOOL))
        return value->as.boolean ? "True" : "False";
    if (is(value, MLVM_K_STRING))
        return std::string(text(value));
    if (is(value, MLVM_K_INTEGER))
        return std::to_string(value->as.integer);
    if (is(value, MLVM_K_NUMBER)) {
        char buffer[64];
        auto encoded = std::to_chars(buffer, buffer + sizeof(buffer), value->as.number);
        std::string result(buffer, encoded.ptr);
        if (std::isfinite(value->as.number) && result.find_first_of(".eE") == result.npos)
            result += ".0";
        return result;
    }
    const auto nested_repr = [](Json item) {
        if (!is(item, MLVM_K_STRING))
            return repr(item);
        std::string quoted = "'";
        for (auto ch : text(item)) {
            if (ch == '\\' || ch == '\'')
                quoted += '\\';
            quoted += ch;
        }
        return quoted + "'";
    };
    if (is(value, MLVM_K_ARRAY)) {
        std::string result = "[";
        for (auto item : sequence(value)) {
            if (result.size() > 1)
                result += ", ";
            result += nested_repr(item);
        }
        return result + "]";
    }
    std::string result = "{";
    for (size_t i = 0; i < value->as.object.len; ++i) {
        if (i)
            result += ", ";
        result += nested_repr(string(value->as.object.keys[i]).get());
        result += ": ";
        result += nested_repr(value->as.object.values[i]);
    }
    return result + "}";
}

std::string string_field(Json value, Text key, Text fallback)
{
    auto found = get(value, key);
    return found ? repr(found) : std::string(fallback);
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
    case MLVM_K_STRING: return !text(value).empty();
    case MLVM_K_ARRAY: return value->as.array.len != 0;
    case MLVM_K_OBJECT: return value->as.object.len != 0;
    }
    return false;
}

bool space(unsigned char ch)
{
    return std::isspace(ch) != 0;
}

Text trim(Text token)
{
    while (!token.empty() && space(token.front()))
        token.remove_prefix(1);
    while (!token.empty() && space(token.back()))
        token.remove_suffix(1);
    return token;
}

std::string lower(Text token)
{
    std::string result(token);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return result;
}

bool parse_int(Text token, Int &result, int base = 10)
{
    token = trim(token);
    const bool negative = token.starts_with("-");
    if (negative || token.starts_with("+"))
        token.remove_prefix(1);
    if (base == 0) {
        base = 10;
        if (token.size() >= 2 && token.front() == '0') {
            switch (token[1]) {
            case 'x': case 'X': base = 16; break;
            case 'b': case 'B': base = 2; break;
            case 'o': case 'O': base = 8; break;
            }
            if (base != 10)
                token.remove_prefix(2);
        }
    }
    if (token.empty())
        return false;
    unsigned long long magnitude = 0;
    auto parsed = std::from_chars(token.data(), token.data() + token.size(), magnitude, base);
    const auto limit = static_cast<unsigned long long>(int_max) + negative;
    if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size() || magnitude > limit)
        return false;
    result = negative && magnitude == limit ? std::numeric_limits<Int>::min()
                                            : (negative ? -static_cast<Int>(magnitude) : static_cast<Int>(magnitude));
    return true;
}

Int as_int(Json value, Text key, Int fallback = 0)
{
    if (!value)
        return fallback;
    if (is(value, MLVM_K_INTEGER))
        return value->as.integer;
    if (is(value, MLVM_K_BOOL))
        return value->as.boolean;
    if (is(value, MLVM_K_NUMBER)) {
        auto number = value->as.number;
        const auto limit = std::ldexp(1.0, std::numeric_limits<Int>::digits);
        if (std::isfinite(number) && number >= -limit && number < limit)
            return static_cast<Int>(number);
    }
    Int parsed = 0;
    if (is(value, MLVM_K_STRING) && parse_int(text(value), parsed))
        return parsed;
    throw std::invalid_argument(std::string(key) + " must be an integer");
}

Int int_field(Json value, Text key, Int fallback)
{
    return as_int(get(value, key), key, fallback);
}

Int add(Int a, Int b)
{
    if (b > int_max - a)
        throw std::invalid_argument("size exceeds the supported integer range");
    return a + b;
}

Int multiply(Int a, Int b)
{
    if (a && b > int_max / a)
        throw std::invalid_argument("size exceeds the supported integer range");
    return a * b;
}

Int align(Int size, Int alignment)
{
    const auto remainder = size % alignment;
    return remainder ? add(size, alignment - remainder) : size;
}

Value metadata(Text name)
{
    const auto *entry = mlvm_catalog_find(std::string(name).c_str());
    if (!entry)
        return object();
    auto catalog_metadata = owned(mlvm_catalog_metadata(entry));
    return clone(get(catalog_metadata.get(), "architecture"));
}

Text family_of(Text module)
{
    const auto separator = module.rfind('_');
    return separator == Text::npos ? module : module.substr(separator + 1);
}

Text architecture_of(Text module)
{
    const auto family = family_of(module);
    if (family != module && one_of(family, {
            "binformat", "encoding", "compute", "thumb2", "altivec", "vzeroupper",
            "bitmanip", "simd128", "avx512", "sse4", "crypto", "xmega", "lasx", "lsx",
            "msa", "vsx", "neon", "btf", "sme", "rvv", "avx2", "fma", "avx", "simd",
            "fp", "sve", "vis", "zba", "zbb", "zc", "v2", "abi"}))
        return module.substr(0, module.size() - family.size() - 1);
    return module;
}

struct NativeWidth {
    Text family;
    Int bits;
};

constexpr NativeWidth native_widths[] = {
    {"avx512", 512}, {"avx2", 256}, {"avx", 256}, {"fma", 256}, {"sse", 128},
    {"sse4", 128}, {"simd", 128}, {"neon", 128}, {"simd128", 128}, {"vsx", 128},
    {"altivec", 128}, {"msa", 128}, {"lsx", 128}, {"lasx", 256}, {"vis", 64},
    {"sve", 0}, {"sme", 0}, {"rvv", 0}, {"crypto", 128},
};

Value vector_operation(Text module, Text operation, Json payload, Json options)
{
    const auto family = family_of(module);
    const auto native = std::find_if(std::begin(native_widths), std::end(native_widths),
                                     [family](auto width) { return width.family == family; });
    const bool select_length = one_of(operation, {"choose_vl", "emit_vl", "configure_vtype"});
    if (!select_length &&
        (native == std::end(native_widths) || !one_of(operation, {
            "lower_sse", "lower_avx", "lower_avx2", "lower_avx512", "lower_gather",
            "lower_permute", "lower_masked", "lower_broadcast", "lower_compress", "lower_fma",
            "lower_sse_fp", "lower_fp16", "lower_bfloat16", "lower_aes", "lower_pclmul",
            "lower_vaes", "lower_sse4", "lower_neon", "lower_sme", "lower_sme2", "lower_sve",
            "lower_rvv", "lower_vsx", "lower_msa", "lower_altivec", "lower_vis", "lower_vis2",
            "lower_vis3", "lower_lsx", "lower_lasx", "lower_simd128", "lower_relaxed_simd",
            "lower_v128_lanes", "lower_saturation", "lower_crc32"})))
        return {};

    auto requested = field(payload, "vector_width", field(payload, "vl", get(options, "vector_width")));
    const Int default_width = native == std::end(native_widths) ? 128 : native->bits;
    const auto width = as_int(is(requested, MLVM_K_NULL) ? nullptr : requested, "vector_width", default_width);
    if (width < 0)
        throw std::invalid_argument("vector_width must be non-negative");
    const auto element = as_int(field(payload, "element_width", get(options, "element_width")),
                                "element_width", 32);
    if (element <= 0)
        throw std::invalid_argument("element_width must be positive");
    auto result = object();
    put(result.get(), "element_width", integer(element));
    put(result.get(), "lanes", integer(width ? std::max<Int>(1, width / element) : 0));
    put(result.get(), "scalable", boolean(default_width == 0));
    if (select_length) {
        put(result.get(), "vector_length", integer(width));
        put(result.get(), "family", string(family));
        return result;
    }
    auto instructions = array();
    for (auto item : sequence(field(payload, "simd_ops", get(payload, "instructions")))) {
        auto entry = is(item, MLVM_K_OBJECT) ? clone(item) : object();
        if (!is(item, MLVM_K_OBJECT))
            put(entry.get(), "opcode", string(repr(item)));
        else if (!get(item, "opcode"))
            put(entry.get(), "opcode", clone(get(item, "op")));
        push(instructions.get(), std::move(entry));
    }
    put(result.get(), "instructions", std::move(instructions));
    put(result.get(), "vector_width", width ? integer(width) : clone(nullptr));
    put(result.get(), "extension", string(family));
    return result;
}

bool floating_type(Text type)
{
    return one_of(lower(trim(type)), {
        "f16", "f32", "f64", "f80", "f128", "float", "double", "long double", "half",
        "bfloat16", "bf16", "float16", "float32", "float64"});
}

Int type_size(Text type, Int pointer_size)
{
    auto token = lower(trim(type));
    token.erase(std::remove_if(token.begin(), token.end(), space), token.end());
    if (one_of(token, {"i8", "u8", "char", "bool"}))
        return 1;
    if (one_of(token, {"i16", "u16", "short", "f16", "bf16", "half", "float16", "bfloat16"}))
        return 2;
    if (one_of(token, {"i32", "u32", "int", "f32", "float", "float32"}))
        return 4;
    if (one_of(token, {"i128", "u128", "f128"}))
        return 16;
    if (one_of(token, {"ptr", "pointer"}))
        return pointer_size;
    return 8;
}

Int homogeneous_count(Json arg, Text arch)
{
    auto explicit_count = get(arg, "hfa");
    if (truth(explicit_count)) {
        const auto count = as_int(explicit_count, "hfa");
        if (count < 0 || count > 4)
            throw std::invalid_argument("hfa must be between zero and four");
        if (count)
            return count;
    }
    if (arch != "aarch64")
        return 0;
    const auto elements = sequence(get(arg, "elements"));
    if (elements.empty() || elements.size() > 4)
        return 0;
    const auto type = lower(trim(text(elements.front())));
    if (floating_type(type) &&
        std::all_of(elements.begin(), elements.end(), [&type](auto item) { return lower(trim(text(item))) == type; }))
        return static_cast<Int>(elements.size());
    return 0;
}

Value abi_operation(Text name, Text arch, Text operation, Json payload)
{
    if ((arch == "spirv" && operation == "assign_ids") ||
        (arch == "wasm" && operation == "assign_locals")) {
        const auto args = require_sequence(field(payload, "args", get(payload, "arguments")), "args");
        auto locations = object();
        Int index = arch == "spirv" ? 1 : 0;
        for (auto arg : args) {
            const auto arg_name = is(arg, MLVM_K_OBJECT)
                ? string_field(arg, "name", string_field(arg, "id", repr(arg)))
                : repr(arg);
            put(locations.get(), arg_name, integer(index++));
        }
        auto result = object();
        put(result.get(), "locations", std::move(locations));
        put(result.get(), "registers_used", integer(static_cast<Int>(args.size())));
        put(result.get(), "stack_args", integer(0));
        return result;
    }

    const bool stack_only = one_of(operation, {"compute_stack_args", "compute_stack_rv"});
    if (!stack_only && !one_of(operation, {
            "assign_args", "assign_regs", "assign_regs_rva", "assign_regs_a32", "assign_regs_avr",
            "assign_regs_bpf", "assign_regs_mips", "assign_regs_ppc", "assign_regs_sparc",
            "assign_regs_tc", "assign_regs_la", "assign_regs_spirv", "assign_regs_dxil",
            "assign_regs_amdgpu", "assign_regs_nvptx", "assign_regs_s390x", "assign_regs_m68k",
            "assign_regs_hexagon", "classify_arg", "classify_aapcs", "lower_to_sysv"}))
        return {};
    auto spec = metadata(name);
    const auto abi = get(spec.get(), "abi");
    const auto word_bytes = std::max<Int>(1, int_field(spec.get(), "word_bits", 64) / 8);
    const auto slot = std::max<Int>(word_bytes, 4);
    const auto alignment = int_field(abi, "stack_alignment", slot);
    const auto convention = string_field(payload, "convention", text(get(abi, "name")));
    const auto convention_key = lower(convention);
    const bool windows = convention_key.find("win") != Text::npos &&
                         convention_key.find("64") != Text::npos;
    const bool win_x64 = arch == "amd64" && windows;
    const auto shadow = int_field(abi, "shadow_space", win_x64 ? 32 : 0);
    if (alignment <= 0 || shadow < 0)
        throw std::invalid_argument("invalid ABI stack alignment or shadow space");

    auto integer_regs = sequence(get(abi, "args"));
    auto float_regs = sequence(get(payload, "float_registers"));
    if (float_regs.empty())
        float_regs = sequence(get(abi, "fpr_args"));
    if (float_regs.empty())
        float_regs = sequence(get(abi, "vector_args"));
    if (float_regs.empty())
        float_regs = sequence(get(abi, "vfp_args"));
    constexpr Text win_integer[] = {"rcx", "rdx", "r8", "r9"};
    constexpr Text win_float[] = {"xmm0", "xmm1", "xmm2", "xmm3"};
    auto args = sequence(get(payload, "args"));
    if (args.empty())
        args = sequence(get(payload, "arguments"));

    auto locations = object();
    auto records = array();
    auto offsets = array();
    size_t integer_next = 0, float_next = 0;
    Int integer_used = 0, float_used = 0, stack_args = 0, stack_size = shadow;
    for (size_t index = 0; index < args.size(); ++index) {
        const auto arg = args[index];
        const auto type = string_field(arg, "type", text(get(arg, "kind")));
        const auto arg_name = is(arg, MLVM_K_OBJECT)
            ? string_field(arg, "name", string_field(arg, "id", "arg" + std::to_string(index)))
            : repr(arg);
        const auto hfa = homogeneous_count(arg, arch);
        const auto elements = sequence(get(arg, "elements"));
        Int inferred_size = type_size(type, word_bytes);
        if (hfa && !elements.empty())
            inferred_size = multiply(hfa, type_size(text(elements.front()), word_bytes));
        const auto size = std::max<Int>(1, int_field(arg, "size", inferred_size));
        const auto float_flag = get(arg, "float");
        const bool floating = float_flag ? truth(float_flag) : (floating_type(type) || hfa != 0);
        Value location;
        if (win_x64 && index < std::size(win_integer)) {
            location = string(floating ? win_float[index] : win_integer[index]);
            if (floating)
                ++float_used;
            else
                ++integer_used;
        } else if (!win_x64 && floating) {
            const auto need = static_cast<size_t>(std::max<Int>(1, hfa));
            if (need <= float_regs.size() - float_next) {
                if (need == 1) {
                    location = clone(float_regs[float_next]);
                } else {
                    location = array();
                    for (size_t i = 0; i < need; ++i)
                        push(location.get(), clone(float_regs[float_next + i]));
                }
                float_next += need;
                float_used += static_cast<Int>(need);
            } else if (arch == "aarch64") {
                float_next = float_regs.size();
            }
        } else if (!win_x64 && integer_next < integer_regs.size()) {
            location = clone(integer_regs[integer_next++]);
            ++integer_used;
        }

        if (!location) {
            const auto natural_alignment = static_cast<Int>(std::bit_floor(static_cast<unsigned long long>(size)));
            const auto arg_alignment = win_x64 ? slot :
                std::min(std::max(natural_alignment, slot), std::max(alignment, slot));
            stack_size = align(stack_size, arg_alignment);
            location = object();
            put(location.get(), "stack_offset", integer(stack_size));
            put(location.get(), "size", integer(size));
            push(offsets.get(), integer(stack_size));
            stack_size = add(stack_size, win_x64 ? slot : align(size, slot));
            ++stack_args;
        }
        auto record = object();
        put(record.get(), "name", string(arg_name));
        put(record.get(), "kind", string(floating ? "float" : "integer"));
        put(record.get(), "size", integer(size));
        put(record.get(), "type", string(type));
        if (hfa >= 2)
            put(record.get(), "hfa", integer(hfa));
        if (is(location.get(), MLVM_K_ARRAY)) {
            auto aggregate = object();
            put(aggregate.get(), "registers", clone(location.get()));
            put(aggregate.get(), "kind", string("hfa"));
            put(locations.get(), arg_name, std::move(aggregate));
        } else {
            put(locations.get(), arg_name, clone(location.get()));
        }
        put(record.get(), "location", std::move(location));
        push(records.get(), std::move(record));
    }
    auto result = object();
    if (stack_only) {
        put(result.get(), "offsets", std::move(offsets));
        put(result.get(), "size", integer(align(stack_size, alignment)));
        put(result.get(), "alignment", integer(alignment));
        return result;
    }
    put(result.get(), "locations", std::move(locations));
    put(result.get(), "classification", std::move(records));
    put(result.get(), "convention", string(convention));
    put(result.get(), "integer_registers_used", integer(integer_used));
    put(result.get(), "float_registers_used", integer(float_used));
    put(result.get(), "registers_used", integer(integer_used));
    put(result.get(), "stack_args", integer(stack_args));
    put(result.get(), "stack_size", integer(align(stack_size, alignment)));
    put(result.get(), "stack_alignment", integer(alignment));
    put(result.get(), "shadow_space", integer(shadow));
    return result;
}

using NamedText = std::pair<Text, Text>;

struct ComputeTarget {
    Text arch;
    Int wave;
    Int max_workgroup;
    Int max_shared;
    std::initializer_list<NamedText> spaces;
    std::initializer_list<NamedText> models;
    std::initializer_list<Text> barrier_scopes;
};

const ComputeTarget compute_targets[] = {
    {"amdgpu", 64, 1024, 65536,
     {{"global", "addrspace(1)"}, {"shared", "LDS/addrspace(3)"}, {"private", "addrspace(5)"},
      {"constant", "addrspace(4)"}, {"flat", "flat"}},
     {{"kernel", "AMDGPU_HSA_Kernel"}, {"device", "AMDGPU_Device"}},
     {"workgroup", "device", "system"}},
    {"nvptx", 32, 1024, 49152,
     {{"global", ".global"}, {"shared", ".shared"}, {"local", ".local"}, {"private", ".local"},
      {"constant", ".const"}},
     {{"kernel", "PTX .entry"}, {"device", "PTX .func"}},
     {"block", "device", "system"}},
    {"spirv", 32, 128, 32768,
     {{"global", "StorageBuffer/Uniform"}, {"shared", "Workgroup"}, {"private", "Function"},
      {"constant", "UniformConstant"}},
     {{"kernel", "Kernel"}, {"glcompute", "GLCompute"}, {"vertex", "Vertex"},
      {"fragment", "Fragment"}, {"compute", "GLCompute"}},
     {"Workgroup", "Device", "Subgroup"}},
    {"directx", 32, 1024, 32768,
     {{"global", "UAV/SRV"}, {"shared", "groupshared"}, {"private", "local"}, {"constant", "cbuffer"}},
     {{"cs", "Compute"}, {"vs", "Vertex"}, {"ps", "Pixel"}, {"lib", "Library"}, {"ms", "Mesh"},
      {"as", "Amplification"}, {"gs", "Geometry"}, {"hs", "Hull"}, {"ds", "Domain"}},
     {"group", "device"}},
};

Text lookup(std::initializer_list<NamedText> values, Text key, Text fallback)
{
    const auto entry = std::find_if(values.begin(), values.end(),
                                    [key](const auto &item) { return item.first == key; });
    return entry == values.end() ? fallback : entry->second;
}

std::vector<Int> workgroup_dimensions(Json payload)
{
    for (auto key : {"workgroup", "workgroup_size", "block_size", "local_size", "threads"}) {
        auto value = get(payload, key);
        if (is(value, MLVM_K_INTEGER) || is(value, MLVM_K_BOOL))
            return {std::max<Int>(1, as_int(value, key))};
        auto list = sequence(value);
        if (!list.empty()) {
            std::vector<Int> dimensions;
            for (auto dim : list)
                dimensions.push_back(std::max<Int>(1, as_int(dim, key)));
            return dimensions;
        }
    }
    return {1};
}

Value compute_operation(Text arch, Text operation, Json payload)
{
    if (!one_of(operation, {
            "lower_spirv", "lower_workgroup", "lower_subgroup", "manage_descriptor_sets",
            "lower_dxil", "lower_wave_ops", "lower_resource_ops", "manage_resource_bindings",
            "lower_nvptx", "lower_lane_ops", "lower_global_memory", "manage_thread_blocks",
            "lower_amdgpu", "lower_tensor_ops", "lower_memory_space", "manage_wavefronts",
            "manage_workgroup_layout", "map_execution_model", "map_shader_stage", "map_kernel_metadata",
            "map_launch_bounds", "manage_shared_memory", "lower_barrier", "lower_compute"}))
        return {};
    const ComputeTarget default_target{arch, 32, 1024, 32768, {}, {}, {"workgroup"}};
    auto match = std::find_if(std::begin(compute_targets), std::end(compute_targets),
                              [arch](const auto &target) { return target.arch == arch; });
    const auto &target = match == std::end(compute_targets) ? default_target : *match;
    auto raw_wave = get(payload, "wave_size");
    const auto wave = raw_wave && !truth(raw_wave) ? 32 : as_int(raw_wave, "wave_size", target.wave);
    if (wave <= 0 || (wave & (wave - 1)))
        throw std::invalid_argument("wave_size must be a positive power of two");
    const auto max_workgroup = int_field(payload, "max_workgroup_size", target.max_workgroup);
    auto raw_shared = field(payload, "shared_memory_bytes", get(payload, "groupshared_bytes"));
    const auto shared = truth(raw_shared) ? as_int(raw_shared, "shared_memory_bytes") : 0;
    if (shared < 0 || max_workgroup <= 0)
        throw std::invalid_argument("shared_memory_bytes must be non-negative and max_workgroup_size positive");

    Int total = 1;
    auto dimensions = array();
    for (auto dim : workgroup_dimensions(payload)) {
        total = multiply(total, dim);
        push(dimensions.get(), integer(dim));
    }
    const auto stage = lower(string_field(payload, "stage", string_field(payload, "execution_model", "kernel")));
    const auto model = lookup(target.models, stage, lookup(target.models, "kernel", "kernel"));
    auto spaces = object();
    for (const auto &[key, value] : target.spaces)
        put(spaces.get(), key, string(value));
    auto scopes = array();
    for (auto item : target.barrier_scopes)
        push(scopes.get(), string(item));
    auto violations = array();
    if (total > max_workgroup) {
        auto violation = object();
        put(violation.get(), "kind", string("workgroup-too-large"));
        put(violation.get(), "total_threads", integer(total));
        put(violation.get(), "limit", integer(max_workgroup));
        push(violations.get(), std::move(violation));
    }
    if (shared > target.max_shared) {
        auto violation = object();
        put(violation.get(), "kind", string("shared-memory-exceeded"));
        put(violation.get(), "bytes", integer(shared));
        put(violation.get(), "limit", integer(target.max_shared));
        push(violations.get(), std::move(violation));
    }

    auto result = object();
    put(result.get(), "architecture", string(arch));
    put(result.get(), "policy", string(operation));
    put(result.get(), "execution_model", string(model));
    put(result.get(), "workgroup", std::move(dimensions));
    put(result.get(), "total_threads", integer(total));
    put(result.get(), "max_workgroup_size", integer(max_workgroup));
    put(result.get(), "wave_size", integer(wave));
    put(result.get(), "waves", integer(total / wave + (total % wave != 0)));
    put(result.get(), "memory_spaces", std::move(spaces));
    put(result.get(), "barrier_scopes", std::move(scopes));
    put(result.get(), "shared_memory_bytes", integer(shared));
    put(result.get(), "max_shared_memory_bytes", integer(target.max_shared));
    put(result.get(), "valid", boolean(total <= max_workgroup && shared <= target.max_shared));
    put(result.get(), "violations", std::move(violations));

    if (one_of(operation, {"map_execution_model", "map_shader_stage"})) {
        put(result.get(), "stage", string(stage));
        put(result.get(), "model", string(model));
    }
    if (one_of(operation, {"lower_memory_space", "manage_shared_memory", "lower_global_memory"})) {
        const auto requested = lower(string_field(payload, "space", string_field(payload, "memory_space", "global")));
        put(result.get(), "space", string(requested));
        put(result.get(), "lowered_space", string(lookup(target.spaces, requested,
                                                        lookup(target.spaces, "global", requested))));
    }
    if (one_of(operation, {"lower_barrier", "manage_wavefronts", "lower_subgroup", "lower_wave_ops", "lower_lane_ops"})) {
        const auto raw_subgroup = get(payload, "subgroup_size");
        const auto subgroup = truth(raw_subgroup) ? as_int(raw_subgroup, "subgroup_size") : wave;
        if (subgroup <= 0)
            throw std::invalid_argument("subgroup_size must be positive");
        put(result.get(), "barrier_scope", string(lower(string_field(payload, "scope", "workgroup"))));
        put(result.get(), "subgroup_size", integer(subgroup));
        put(result.get(), "lane_mask_bits", integer(subgroup));
    }
    if (operation == "lower_tensor_ops") {
        const auto shape = field(payload, "shape", get(payload, "tensor_shape"));
        if (!shape || is(shape, MLVM_K_ARRAY)) {
            auto tensor_shape = array();
            if (!shape) {
                push(tensor_shape.get(), integer(1));
                push(tensor_shape.get(), integer(1));
            } else {
                for (auto dimension : sequence(shape))
                    push(tensor_shape.get(), integer(as_int(dimension, "tensor_shape")));
            }
            put(result.get(), "tensor_shape", std::move(tensor_shape));
        }
        put(result.get(), "fragment", string(string_field(payload, "fragment", "row_major")));
    }
    if (one_of(operation, {"manage_descriptor_sets", "lower_resource_ops", "manage_resource_bindings"})) {
        auto sets = field(payload, "descriptor_sets", get(payload, "set_count"));
        put(result.get(), "descriptor_sets", integer(truth(sets) ? as_int(sets, "descriptor_sets") : 1));
        put(result.get(), "binding_space", string(string_field(payload, "space", "space0")));
    }
    return result;
}

struct FixedTarget {
    Text arch;
    std::initializer_list<NamedText> instructions;
};

const FixedTarget fixed_targets[] = {
    {"aarch64", {{"nop", "1f2003d5"}, {"ret", "c0035fd6"}, {"brk", "000020d4"},
        {"brk #0", "000020d4"}, {"hlt", "000040d4"}, {"hlt #0", "000040d4"},
        {"svc", "010000d4"}, {"svc #0", "010000d4"}, {"hvc", "020000d4"}, {"hvc #0", "020000d4"},
        {"wfe", "5f2003d5"}, {"wfi", "7f2003d5"}, {"yield", "3f2003d5"}, {"sev", "9f2003d5"},
        {"sevl", "bf2003d5"}, {"eret", "e0039fd6"}, {"drps", "e003bfd6"}, {"bti", "1f2403d5"},
        {"bti c", "5f2403d5"}, {"bti j", "9f2403d5"}, {"bti jc", "df2403d5"},
        {"paciasp", "3f2303d5"}, {"autiasp", "bf2303d5"}}},
    {"arm32", {{"nop", "00bf"}, {"bx", "7047"}, {"bx lr", "7047"}, {"udf", "00de"},
        {"udf #0", "00de"}, {"wfe", "20bf"}, {"wfi", "30bf"}, {"yield", "10bf"}, {"sev", "40bf"},
        {"bkpt", "00be"}, {"bkpt #0", "00be"}}},
    {"avr", {{"nop", "0000"}, {"ret", "0895"}, {"reti", "1895"}, {"sleep", "8895"}, {"wdr", "a895"},
        {"break", "9895"}, {"sei", "7894"}, {"cli", "f894"}, {"sec", "0894"}, {"ijmp", "0994"},
        {"eijmp", "1994"}, {"rjmp", "00c0"}}},
    {"bpf", {{"exit", "9500000000000000"}, {"call", "8500000000000000"}, {"ja", "0500000000000000"},
        {"mov r0,0", "b700000000000000"}, {"mov r0,r1", "bf10000000000000"}}},
    {"mips64", {{"nop", "00000000"}, {"jr", "0800e003"}, {"jr $ra", "0800e003"}, {"syscall", "0c000000"},
        {"break", "0d000000"}, {"sync", "0f000000"}, {"eret", "18000042"}, {"ssnop", "40000000"}}},
    {"ppc64", {{"nop", "00000060"}, {"blr", "2000804e"}, {"bctr", "2004804e"}, {"sc", "02000044"},
        {"sync", "ac04007c"}, {"isync", "2c01004c"}, {"rfi", "6400004c"}}},
    {"riscv64", {{"nop", "13000000"}, {"ret", "67800000"}, {"ebreak", "73001000"}, {"ecall", "73000000"},
        {"fence", "0f00f00f"}, {"fence.i", "0f100000"}, {"wfi", "73005010"}, {"mret", "73002030"},
        {"sret", "73002010"}, {"unimp", "00000000"}, {"c.nop", "0100"}, {"c.ebreak", "0290"},
        {"c.ret", "8280"}}},
    {"sparc64", {{"nop", "01000000"}, {"ret", "81c7e008"}, {"retl", "81c3e008"}, {"ta", "91d02000"},
        {"ta 0", "91d02000"}, {"flush", "81d80000"}}},
    {"wasm", {{"nop", "01"}, {"unreachable", "00"}, {"return", "0f"}, {"end", "0b"}, {"else", "05"},
        {"drop", "1a"}, {"select", "1b"}}},
    {"spirv", {{"nop", "00000100"}, {"return", "fd000100"}, {"unreachable", "ff000100"},
        {"opnop", "00000100"}, {"opreturn", "fd000100"}, {"opunreachable", "ff000100"}}},
    {"loongarch64", {{"nop", "00004003"}, {"ret", "2000004c"}, {"jr $ra", "2000004c"}}},
    {"amdgpu", {{"nop", "000080bf"}, {"s_nop", "000080bf"}, {"s_nop 0", "000080bf"},
        {"s_endpgm", "000081bf"}, {"s_barrier", "00008abf"}, {"s_waitcnt", "00008cbf"},
        {"s_waitcnt 0", "00008cbf"}, {"s_branch", "000082bf"}, {"s_branch 0", "000082bf"}}},
    {"s390x", {{"nop", "0700"}, {"br r14", "07fe"}, {"br %r14", "07fe"}, {"bcr", "0700"},
        {"bcr 0,0", "0700"}, {"bcr 0,%r0", "0700"}}},
    {"m68k", {{"nop", "4e71"}, {"rts", "4e75"}, {"rte", "4e73"}, {"trap", "4e40"},
        {"trap #0", "4e40"}, {"rtr", "4e77"}}},
    {"hexagon", {{"nop", "0000007f"}}},
    {"tricore", {{"nop", "0000"}}},
};

void append_bytes(Bytes &bytes, std::uint64_t word, unsigned width, bool big_endian = false)
{
    for (unsigned i = 0; i < width; ++i) {
        const auto shift = 8 * (big_endian ? width - 1 - i : i);
        bytes.push_back(static_cast<unsigned char>(word >> shift));
    }
}

std::string hex(const Bytes &bytes)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (auto byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

Value byte_array(const Bytes &bytes)
{
    auto result = array();
    for (auto byte : bytes)
        push(result.get(), integer(byte));
    return result;
}

Value encoded_bytes(const Bytes &bytes)
{
    auto result = object();
    put(result.get(), "bytes", byte_array(bytes));
    put(result.get(), "hex", string(hex(bytes)));
    return result;
}

enum class RvForm { none, upper, jump, branch, memory, store, registers, immediate, shift64, shift32 };
enum class RvSource { base, rv64 };

struct RvEncoding {
    Text mnemonic;
    RvForm form;
    std::uint32_t base;
    std::uint32_t mask;
    RvSource source;
    Int source_line;
    Int limestone_line;
};

constexpr RvEncoding rv64i_encodings[] = {
#include "rv64i_facts.inc"
};

struct EncodedInstruction {
    Bytes bytes;
    std::string symbol;
    Int relocation_offset = 0;
    const RvEncoding *rv64i = nullptr;
};

Value relocations(const EncodedInstruction &encoded, Int base_offset = 0)
{
    auto result = array();
    if (!encoded.symbol.empty()) {
        auto relocation = object();
        put(relocation.get(), "type", string("pc32"));
        put(relocation.get(), "symbol", string(encoded.symbol));
        put(relocation.get(), "offset", integer(add(base_offset, encoded.relocation_offset)));
        put(relocation.get(), "addend", integer(-4));
        push(result.get(), std::move(relocation));
    }
    return result;
}

Value instruction_result(const EncodedInstruction &encoded, Text instruction)
{
    auto result = encoded_bytes(encoded.bytes);
    put(result.get(), "relocations", relocations(encoded));
    put(result.get(), "size", integer(static_cast<Int>(encoded.bytes.size())));
    put(result.get(), "instruction", string(instruction));
    if (const auto *encoding = encoded.rv64i) {
        auto evidence = object();
        const auto source = encoding->source == RvSource::base ? "rv_i" : "rv64_i";
        put(evidence.get(), "path",
            string(std::string(".aux/sources-of-truth/infobank/RISCV-Opdoes/extensions/") + source));
        put(evidence.get(), "line", integer(encoding->source_line));
        put(evidence.get(), "base", integer(encoding->base));
        put(evidence.get(), "mask", integer(encoding->mask));
        put(evidence.get(), "verified_path", string("limestone/metacode/infobank/isa/riscv64.isa"));
        put(evidence.get(), "verified_line", integer(encoding->limestone_line));
        put(result.get(), "evidence", std::move(evidence));
    }
    return result;
}

Text first_token(Text instruction)
{
    instruction = trim(instruction);
    const auto end = std::find_if(instruction.begin(), instruction.end(), space);
    return instruction.substr(0, static_cast<size_t>(end - instruction.begin()));
}

std::vector<Text> operands(Text instruction)
{
    auto tail = trim(instruction.substr(first_token(instruction).size()));
    std::vector<Text> result;
    while (!tail.empty()) {
        const auto comma = tail.find(',');
        auto operand = trim(tail.substr(0, comma));
        if (operand.empty())
            throw std::invalid_argument("missing instruction operand");
        result.push_back(operand);
        if (comma == Text::npos)
            break;
        tail = trim(tail.substr(comma + 1));
        if (tail.empty())
            throw std::invalid_argument("missing instruction operand");
    }
    return result;
}

std::uint32_t rv_register(Text operand)
{
    const auto name = lower(operand);
    Int number = 0;
    if (name.starts_with('x') && parse_int(Text(name).substr(1), number) &&
        number >= 0 && number <= 31 && name == "x" + std::to_string(number))
        return static_cast<std::uint32_t>(number);
    // RISC-V integer ABI aliases, in register encoding order.
    constexpr Text aliases[] = {
        "zero", "ra", "sp", "gp", "tp", "t0", "t1", "t2", "s0", "s1",
        "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7", "s2", "s3",
        "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11", "t3", "t4", "t5", "t6",
    };
    if (name == "fp")
        return 8;
    const auto match = std::find(std::begin(aliases), std::end(aliases), name);
    if (match == std::end(aliases))
        throw std::invalid_argument("invalid RV64I register: " + name);
    return static_cast<std::uint32_t>(match - std::begin(aliases));
}

std::uint32_t rv_immediate(Text operand, unsigned bits, bool signed_, unsigned alignment = 1)
{
    Int value = 0;
    const auto limit = Int{1} << (bits - signed_);
    if (!parse_int(operand, value, 0) || value < (signed_ ? -limit : 0) || value >= limit ||
        value % alignment != 0)
        throw std::invalid_argument("out-of-range, unaligned, or nonnumeric RV64I immediate: " +
                                    std::string(operand));
    return static_cast<std::uint32_t>(value) & ((std::uint32_t{1} << bits) - 1);
}

std::uint32_t rv_operand_bits(RvForm form, const std::vector<Text> &args)
{
    const auto require = [&](size_t count) {
        if (args.size() != count)
            throw std::invalid_argument("wrong number of RV64I operands");
    };
    switch (form) {
    case RvForm::none:
        require(0);
        return 0;
    case RvForm::upper:
        require(2);
        return (rv_register(args[0]) << 7) | (rv_immediate(args[1], 20, false) << 12);
    case RvForm::jump: {
        require(2);
        const auto imm = rv_immediate(args[1], 21, true, 2);
        return (rv_register(args[0]) << 7) | (imm & 0x0ff000) |
               ((imm & 0x000800) << 9) | ((imm & 0x0007fe) << 20) |
               ((imm & 0x100000) << 11);
    }
    case RvForm::branch: {
        require(3);
        const auto imm = rv_immediate(args[2], 13, true, 2);
        return (rv_register(args[0]) << 15) | (rv_register(args[1]) << 20) |
               ((imm & 0x800) >> 4) | ((imm & 0x01e) << 7) |
               ((imm & 0x7e0) << 20) | ((imm & 0x1000) << 19);
    }
    case RvForm::memory:
    case RvForm::store: {
        require(2);
        const auto open = args[1].find('(');
        if (open == Text::npos || !args[1].ends_with(')'))
            throw std::invalid_argument("RV64I memory operand must use offset(register)");
        const auto offset = trim(args[1].substr(0, open));
        const auto base = rv_register(trim(args[1].substr(open + 1, args[1].size() - open - 2)));
        const auto imm = offset.empty() ? 0 : rv_immediate(offset, 12, true);
        const auto reg = rv_register(args[0]);
        if (form == RvForm::store)
            return (base << 15) | (reg << 20) | ((imm & 0x01f) << 7) | ((imm & 0xfe0) << 20);
        return (base << 15) | (reg << 7) | (imm << 20);
    }
    case RvForm::registers:
        require(3);
        return (rv_register(args[0]) << 7) | (rv_register(args[1]) << 15) |
               (rv_register(args[2]) << 20);
    case RvForm::immediate:
    case RvForm::shift64:
    case RvForm::shift32: {
        require(3);
        const bool signed_ = form == RvForm::immediate;
        const unsigned width = signed_ ? 12 : (form == RvForm::shift64 ? 6 : 5);
        return (rv_register(args[0]) << 7) | (rv_register(args[1]) << 15) |
               (rv_immediate(args[2], width, signed_) << 20);
    }
    }
    throw std::logic_error("invalid RV64I encoding form");
}

EncodedInstruction fixed_instruction(Text arch, Text operation, Text instruction)
{
    instruction = trim(instruction);
    const auto mnemonic = first_token(instruction);
    auto key = lower(mnemonic);
    const auto args = operands(instruction);
    if (arch == "riscv64" && operation == "encode_rv64i") {
        for (const auto &encoding : rv64i_encodings) {
            if (encoding.mnemonic != key)
                continue;
            const auto fields = rv_operand_bits(encoding.form, args);
            if (fields & encoding.mask)
                throw std::logic_error("RV64I operand fields overlap fixed bits");
            EncodedInstruction result;
            append_bytes(result.bytes, encoding.base | fields, 4);
            result.rv64i = &encoding;
            return result;
        }
    }
    if (arch == "ppc32") arch = "ppc64";
    if (arch == "mips32") arch = "mips64";
    if (arch == "loongarch32") arch = "loongarch64";
    if (arch == "riscv32") arch = "riscv64";
    auto target = std::find_if(std::begin(fixed_targets), std::end(fixed_targets),
                               [arch](const auto &item) { return item.arch == arch; });
    bool first = true;
    for (auto operand : args) {
        key += first ? ' ' : ',';
        key += lower(operand);
        first = false;
    }
    if (operation == "encode_compressed" && arch == "riscv64" && one_of(key, {"nop", "ret", "ebreak"}))
        key = "c." + key;
    const auto digits = target == std::end(fixed_targets) ? Text{} : lookup(target->instructions, key, {});
    if (digits.empty())
        throw std::invalid_argument(std::string(arch) + ": unsupported textual instruction '" +
                                    std::string(instruction) + "'; use a structured encoding");
    EncodedInstruction result;
    for (size_t i = 0; i < digits.size(); i += 2) {
        unsigned value = 0;
        std::from_chars(digits.data() + i, digits.data() + i + 2, value, 16);
        result.bytes.push_back(static_cast<unsigned char>(value));
    }
    return result;
}

bool domas_baseline(Text mnemonic)
{
    return one_of(mnemonic, {
        "nop", "ret", "int3", "syscall", "push", "pop", "inc", "dec", "not", "neg", "idiv", "div",
        "call", "jmp", "je", "jne", "jg", "jge", "jl", "jle", "ja", "jae", "jb", "jbe", "mov", "add",
        "sub", "and", "or", "xor", "cmp", "imul", "shl", "shr", "sar", "lea", "test", "movsx", "movzx",
        "sete", "setne", "setg", "setge", "setl", "setle", "cmovne", "cmove"});
}

struct X86Register {
    unsigned number;
    unsigned width;
};

bool parse_x86_register(Text name, X86Register &reg)
{
    constexpr Text names64[] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"};
    constexpr Text names32[] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
    const auto token = lower(name);
    for (unsigned i = 0; i < std::size(names64); ++i) {
        if (token == names64[i] || token == names32[i]) {
            reg = {i, token.front() == 'r' ? 64u : 32u};
            return true;
        }
    }
    if (!token.starts_with("r"))
        return false;
    auto index = Text(token).substr(1);
    const bool dword = index.ends_with("d");
    if (dword)
        index.remove_suffix(1);
    Int number = 0;
    if (!parse_int(index, number) || number < 8 || number > 15 ||
        index != std::to_string(number))
        return false;
    reg = {static_cast<unsigned>(number), dword ? 32u : 64u};
    return true;
}

X86Register x86_register(Text name)
{
    X86Register reg{};
    if (!parse_x86_register(name, reg))
        throw std::invalid_argument("unknown register '" + std::string(name) + "'");
    return reg;
}

void rex(Bytes &bytes, bool wide, unsigned reg, unsigned rm)
{
    const auto prefix = 0x40 | (wide ? 8 : 0) | (reg >= 8 ? 4 : 0) | (rm >= 8 ? 1 : 0);
    if (prefix != 0x40)
        bytes.push_back(static_cast<unsigned char>(prefix));
}

unsigned modrm(unsigned mod, unsigned reg, unsigned rm)
{
    return (mod << 6) | ((reg & 7) << 3) | (rm & 7);
}

EncodedInstruction x86_instruction(Text instruction)
{
    instruction = trim(instruction);
    const auto mnemonic = lower(first_token(instruction));
    if (!domas_baseline(mnemonic))
        throw std::invalid_argument("unknown instruction '" + mnemonic + "' for DomAS x86-64 backend");
    const auto args = operands(instruction);
    EncodedInstruction result;
    auto &bytes = result.bytes;
    if (args.empty()) {
        if (mnemonic == "nop") bytes = {0x90};
        if (mnemonic == "ret") bytes = {0xc3};
        if (mnemonic == "int3") bytes = {0xcc};
        if (mnemonic == "syscall") bytes = {0x0f, 0x05};
        if (!bytes.empty())
            return result;
    }
    if (args.size() == 1) {
        constexpr std::pair<Text, unsigned char> branches[] = {
            {"je", 0x84}, {"jne", 0x85}, {"jg", 0x8f}, {"jge", 0x8d}, {"jl", 0x8c},
            {"jle", 0x8e}, {"ja", 0x87}, {"jae", 0x83}, {"jb", 0x82}, {"jbe", 0x86},
        };
        auto branch = std::find_if(std::begin(branches), std::end(branches),
                                   [&mnemonic](const auto &entry) { return entry.first == mnemonic; });
        if (mnemonic == "call" || mnemonic == "jmp" || branch != std::end(branches)) {
            X86Register reg{};
            if (parse_x86_register(args[0], reg)) {
                if (branch != std::end(branches) || reg.width != 64)
                    throw std::invalid_argument("invalid indirect branch operand");
                rex(bytes, false, 0, reg.number);
                bytes.push_back(0xff);
                bytes.push_back(static_cast<unsigned char>(modrm(3, mnemonic == "call" ? 2 : 4, reg.number)));
                return result;
            }
            if (branch != std::end(branches))
                bytes = {0x0f, branch->second};
            else
                bytes = {static_cast<unsigned char>(mnemonic == "call" ? 0xe8 : 0xe9)};
            result.relocation_offset = static_cast<Int>(bytes.size());
            append_bytes(bytes, 0, 4);
            result.symbol = args[0];
            return result;
        }
        const auto reg = x86_register(args[0]);
        if (mnemonic == "push" || mnemonic == "pop") {
            if (reg.width != 64)
                throw std::invalid_argument("push and pop require 64-bit registers");
            rex(bytes, false, 0, reg.number);
            bytes.push_back(static_cast<unsigned char>((mnemonic == "push" ? 0x50 : 0x58) + (reg.number & 7)));
            return result;
        }
        constexpr std::pair<Text, unsigned> unary[] = {
            {"inc", 0}, {"dec", 1}, {"not", 2}, {"neg", 3}, {"div", 6}, {"idiv", 7},
        };
        auto op = std::find_if(std::begin(unary), std::end(unary),
                               [&mnemonic](const auto &entry) { return entry.first == mnemonic; });
        if (op != std::end(unary)) {
            rex(bytes, reg.width == 64, 0, reg.number);
            bytes.push_back(op->second < 2 ? 0xff : 0xf7);
            bytes.push_back(static_cast<unsigned char>(modrm(3, op->second, reg.number)));
            return result;
        }
    }
    if (args.size() == 2) {
        const auto dst = x86_register(args[0]);
        Int immediate = 0;
        if (mnemonic == "mov" && parse_int(args[1], immediate, 0)) {
            if (dst.width == 32 && (immediate < -0x80000000LL || immediate > 0xffffffffLL))
                throw std::invalid_argument("immediate does not fit the destination register");
            rex(bytes, dst.width == 64, 0, dst.number);
            bytes.push_back(static_cast<unsigned char>(0xb8 + (dst.number & 7)));
            append_bytes(bytes, static_cast<std::uint64_t>(immediate), dst.width / 8);
            return result;
        }
        const auto src = x86_register(args[1]);
        if (src.width != dst.width)
            throw std::invalid_argument("x86 operands must have the same register width");
        constexpr std::pair<Text, unsigned char> binary[] = {
            {"mov", 0x89}, {"add", 0x01}, {"sub", 0x29}, {"and", 0x21}, {"or", 0x09}, {"xor", 0x31},
            {"cmp", 0x39}, {"test", 0x85}, {"imul", 0xaf}, {"cmove", 0x44}, {"cmovne", 0x45},
        };
        auto op = std::find_if(std::begin(binary), std::end(binary),
                               [&mnemonic](const auto &entry) { return entry.first == mnemonic; });
        if (op != std::end(binary)) {
            const bool two_byte = one_of(mnemonic, {"imul", "cmove", "cmovne"});
            const auto reg = two_byte ? dst.number : src.number;
            const auto rm = two_byte ? src.number : dst.number;
            rex(bytes, dst.width == 64, reg, rm);
            if (two_byte)
                bytes.push_back(0x0f);
            bytes.push_back(op->second);
            bytes.push_back(static_cast<unsigned char>(modrm(3, reg, rm)));
            return result;
        }
    }
    throw std::invalid_argument("unsupported DomAS operand form: '" + std::string(instruction) + "'");
}

Value encode_operation(Text name, Text arch, Text operation, Json payload)
{
    const bool x86 = arch == "amd64" || arch == "x86";
    if (operation == "validate_domas_instruction" && x86) {
        const auto mnemonic = lower(trim(text(get(payload, "mnemonic"))));
        if (!domas_baseline(mnemonic))
            throw std::invalid_argument(mnemonic.empty() ? "missing mnemonic" : "unknown DomAS instruction '" + mnemonic + "'");
        auto result = object();
        put(result.get(), "supported", boolean(true));
        put(result.get(), "mnemonic", string(mnemonic));
        put(result.get(), "arch", string("x86-64"));
        put(result.get(), "backend", string(name));
        return result;
    }
    const bool word_operation = one_of(operation, {
        "encode_a64", "encode_fixed32", "encode_fixed16", "encode_x86", "encode_vex", "encode_amdgpu",
        "encode_instruction", "encode_t16", "encode_t32", "encode_avr16", "encode_avr32",
        "encode_bpf64", "encode_lddw", "encode_dxil", "encode_hexagon", "encode_la64", "encode_lsx",
        "encode_lasx", "encode_m68k", "encode_mips64", "encode_micromips", "encode_dsp", "encode_ptx",
        "encode_ppc32", "encode_altivec", "encode_rv64i", "encode_compressed", "encode_bitmanip",
        "encode_s390x", "encode_sparc", "encode_vis", "encode_spirv_words", "encode_tc16", "encode_tc32",
    });
    if (!word_operation && !one_of(operation,
            {"encode_modrm", "encode_bitfields", "encode_leb128", "encode_control", "encode_indirect", "encode_addr_modes"}))
        return {};
    if (const auto instruction = get(payload, "instruction");
        instruction && !(x86 && operation == "encode_x86" && is(instruction, MLVM_K_NULL))) {
        if (!is(instruction, MLVM_K_STRING))
            throw std::invalid_argument("instruction must be a string");
        const auto source = text(instruction);
        const auto encoded = x86 ? x86_instruction(source) : fixed_instruction(arch, operation, source);
        return instruction_result(encoded, source);
    }
    const auto list = get(payload, "instructions");
    if (x86 && operation == "encode_x86" && is(list, MLVM_K_ARRAY)) {
        auto instructions = array();
        auto all_relocations = array();
        Bytes combined;
        for (auto item : sequence(list)) {
            if (!is(item, MLVM_K_STRING))
                throw std::invalid_argument("instructions must be strings");
            const auto source = text(item);
            const auto encoded = x86_instruction(source);
            auto fixups = relocations(encoded, static_cast<Int>(combined.size()));
            for (auto fixup : sequence(fixups.get()))
                push(all_relocations.get(), clone(fixup));
            combined.insert(combined.end(), encoded.bytes.begin(), encoded.bytes.end());
            push(instructions.get(), instruction_result(encoded, source));
        }
        auto result = encoded_bytes(combined);
        put(result.get(), "instructions", std::move(instructions));
        put(result.get(), "relocations", std::move(all_relocations));
        return result;
    }
    if (operation == "encode_modrm") {
        const auto mod = int_field(payload, "mod", 3);
        const auto reg = int_field(payload, "reg", 0);
        const auto rm = int_field(payload, "rm", 0);
        if (mod < 0 || mod > 3 || reg < 0 || reg > 7 || rm < 0 || rm > 7)
            throw std::invalid_argument("ModR/M fields are out of range");
        const auto byte = static_cast<unsigned char>(modrm(static_cast<unsigned>(mod), static_cast<unsigned>(reg),
                                                          static_cast<unsigned>(rm)));
        auto result = encoded_bytes({byte});
        put(result.get(), "byte", integer(byte));
        return result;
    }
    if (operation == "encode_bitfields") {
        std::uint32_t word = 0;
        for (auto entry : require_sequence(get(payload, "fields"), "fields")) {
            const auto field_value = get(entry, "value");
            const auto field_shift = get(entry, "shift");
            const auto field_width = get(entry, "width");
            if (!field_value || !field_shift || !field_width)
                throw std::invalid_argument("bitfield entries require value, shift and width");
            const auto value = as_int(field_value, "value");
            const auto shift = as_int(field_shift, "shift");
            const auto width = as_int(field_width, "width");
            if (shift < 0 || shift >= 32 || width <= 0 || width > 32 - shift ||
                value < 0 || static_cast<std::uint64_t>(value) >= (std::uint64_t{1} << width))
                throw std::invalid_argument("invalid bitfield value, shift, or width");
            word |= static_cast<std::uint32_t>(value) << shift;
        }
        Bytes bytes;
        append_bytes(bytes, word, 4);
        auto result = encoded_bytes(bytes);
        put(result.get(), "word", integer(word));
        return result;
    }
    if (operation == "encode_leb128") {
        const bool signed_ = truth(get(payload, "signed"));
        auto chunks = array();
        Bytes bytes;
        for (auto item : require_sequence(get(payload, "values"), "values")) {
            auto value = as_int(item, "values");
            if (value < 0 && !signed_)
                throw std::invalid_argument("unsigned LEB128 cannot encode a negative value");
            Bytes chunk;
            bool more;
            do {
                auto byte = static_cast<unsigned char>(value & 0x7f);
                value >>= 7;
                more = signed_ ? !((value == 0 && !(byte & 0x40)) || (value == -1 && (byte & 0x40)))
                               : value != 0;
                if (more)
                    byte |= 0x80;
                chunk.push_back(byte);
            } while (more);
            bytes.insert(bytes.end(), chunk.begin(), chunk.end());
            push(chunks.get(), byte_array(chunk));
        }
        auto result = object();
        put(result.get(), "bytes", byte_array(bytes));
        put(result.get(), "values", std::move(chunks));
        return result;
    }

    // Raw numeric instruction words remain available alongside the textual encoders.
    const auto raw = field(payload, "values", get(payload, "words"));
    if (!word_operation)
        return {};
    const auto values = require_sequence(raw, "values");
    // The structured values interface serializes caller-provided words. Its
    // defaults are independent of the ISA byte order used for textual forms.
    const auto default_width = operation.find("16") == Text::npos ? 4 : 2;
    const auto requested_width = int_field(payload, "width", default_width);
    if (requested_width != 1 && requested_width != 2 && requested_width != 4 && requested_width != 8)
        throw std::invalid_argument("word width must be 1, 2, 4 or 8 bytes");
    const auto width = static_cast<unsigned>(requested_width);
    const auto byte_order = string_field(payload, "endianness", "little");
    if (!one_of(byte_order, {"little", "big"}))
        throw std::invalid_argument("endianness must be 'little' or 'big'");
    Bytes bytes;
    for (auto item : values) {
        std::uint64_t value = 0;
        if (is(item, MLVM_K_STRING)) {
            auto token = trim(text(item));
            const int base = token.starts_with("0x") ? 16 : 10;
            if (base == 16)
                token.remove_prefix(2);
            else if (token.starts_with("+"))
                token.remove_prefix(1);
            auto parsed = std::from_chars(token.data(), token.data() + token.size(), value, base);
            if (parsed.ec != std::errc{} || parsed.ptr != token.data() + token.size())
                throw std::invalid_argument("cannot encode value '" + std::string(text(item)) + "'");
        } else {
            if (!is(item, MLVM_K_INTEGER) && !is(item, MLVM_K_BOOL))
                throw std::invalid_argument("values must be integers or integer strings");
            const auto number = as_int(item, "values");
            if (number < 0)
                throw std::invalid_argument("cannot encode a negative instruction word");
            value = static_cast<std::uint64_t>(number);
        }
        if (width < 8 && value >= (std::uint64_t{1} << (8 * width)))
            throw std::invalid_argument("instruction word does not fit encoding width");
        append_bytes(bytes, value, width, byte_order == "big");
    }
    auto result = encoded_bytes(bytes);
    put(result.get(), "width", integer(width));
    put(result.get(), "count", integer(static_cast<Int>(values.size())));
    return result;
}

std::vector<Json> instructions_from(Json payload)
{
    for (auto key : {"instructions", "ops", "machine_ir", "ir"})
        if (const auto value = get(payload, key))
            return require_sequence(value, key);
    return {};
}

// Architecture extensions consume selected machine operands; they do not
// allocate registers or infer whether floating-point contraction is legal.
struct ExtensionInstruction {
    std::string mnemonic;
    std::vector<Text> args;
};

ExtensionInstruction extension_instruction(Json input)
{
    if (is(input, MLVM_K_STRING)) {
        const auto source = trim(text(input));
        return {lower(first_token(source)), operands(source)};
    }
    if (!is(input, MLVM_K_OBJECT))
        throw std::invalid_argument("extension instruction must be a string or machine record");
    const auto mnemonic = text(field(input, "opcode", get(input, "op")));
    if (mnemonic.empty() && get(input, "text"))
        return extension_instruction(get(input, "text"));
    if (mnemonic.empty())
        throw std::invalid_argument("extension instruction requires an opcode");
    ExtensionInstruction result{lower(mnemonic), {}};
    for (auto arg : require_sequence(field(input, "operands", get(input, "args")), "operands")) {
        if (!is(arg, MLVM_K_STRING) || trim(text(arg)).empty())
            throw std::invalid_argument("extension operands must be nonempty strings");
        result.args.push_back(trim(text(arg)));
    }
    return result;
}

void require_operands(const ExtensionInstruction &instruction, size_t count)
{
    if (instruction.args.size() != count)
        throw std::invalid_argument(instruction.mnemonic + " requires " + std::to_string(count) + " operands");
}

unsigned numbered_register(Text operand, Text prefix, unsigned limit)
{
    const auto token = lower(operand);
    Int reg = 0;
    if (!token.starts_with(prefix) || !parse_int(Text(token).substr(prefix.size()), reg) ||
        reg < 0 || reg >= limit || token != std::string(prefix) + std::to_string(reg))
        throw std::invalid_argument("invalid " + std::string(prefix) + " register: " + token);
    return static_cast<unsigned>(reg);
}

void require_feature(Json payload, Json options, Text feature)
{
    const auto features = field(payload, "features", get(options, "features"));
    if (!features)
        return;
    bool enabled = false;
    for (const auto entry : require_sequence(features, "features")) {
        if (!is(entry, MLVM_K_STRING))
            throw std::invalid_argument("features must contain strings");
        enabled |= text(entry) == feature || (feature == "zmmul" && text(entry) == "m");
    }
    if (!enabled)
        throw std::invalid_argument("target requires feature '" + std::string(feature) + "'");
}

unsigned encoding_base(std::initializer_list<std::pair<Text, unsigned>> values, Text mnemonic)
{
    for (const auto &[name, value] : values)
        if (name == mnemonic)
            return value;
    return 0;
}

Bytes vex_register_instruction(unsigned dst, unsigned src1, unsigned src2,
                               unsigned prefix, bool wide, bool ymm, unsigned opcode)
{
    const auto map = 2u; // 0F 38
    const auto vex2 = (dst < 8 ? 0x80 : 0) | 0x40 | (src2 < 8 ? 0x20 : 0) | map;
    const auto vex3 = (wide ? 0x80 : 0) | ((src1 ^ 15u) << 3) | (ymm ? 4 : 0) | prefix;
    return {0xc4, static_cast<unsigned char>(vex2), static_cast<unsigned char>(vex3),
            static_cast<unsigned char>(opcode), static_cast<unsigned char>(modrm(3, dst, src2))};
}

Bytes x86_extension(Text arch, Text op, ExtensionInstruction &instruction, Json payload, Json options)
{
    auto &mnemonic = instruction.mnemonic;
    const auto &args = instruction.args;
    if (op == "lower_vzeroupper") {
        if (mnemonic != "vzeroupper")
            return {};
        require_operands(instruction, 0);
        require_feature(payload, options, "avx");
        return {0xc5, 0xf8, 0x77};
    }
    if (op == "lower_x87") {
        const auto base = encoding_base({{"fadd", 0xc0}, {"fmul", 0xc8}, {"fsub", 0xe0}, {"fdiv", 0xf0}},
                                        mnemonic);
        if (!base)
            return {};
        require_operands(instruction, 2);
        if (lower(args[0]) != "st0")
            throw std::invalid_argument("x87 lowering requires st0 as the destination");
        require_feature(payload, options, "x87");
        return {0xd8, static_cast<unsigned char>(base | numbered_register(args[1], "st", 8))};
    }
    if (op == "lower_sse_fp") {
        if (one_of(mnemonic, {"fadd", "fsub", "fmul", "fdiv"})) {
            const auto type = text(get(payload, "type"));
            if (type != "f32" && type != "f64")
                throw std::invalid_argument("scalar FP lowering requires type f32 or f64");
            mnemonic = mnemonic.substr(1) + (type == "f32" ? "ss" : "sd");
        }
        if (!mnemonic.ends_with("ss") && !mnemonic.ends_with("sd"))
            return {};
        const auto base = encoding_base({{"add", 0x58}, {"mul", 0x59}, {"sub", 0x5c}, {"div", 0x5e}},
                                        Text(mnemonic).substr(0, mnemonic.size() - 2));
        if (!base)
            return {};
        require_operands(instruction, 2);
        const bool single = mnemonic.ends_with("ss");
        require_feature(payload, options, single ? "sse" : "sse2");
        const auto dst = numbered_register(args[0], "xmm", 16);
        const auto src = numbered_register(args[1], "xmm", 16);
        Bytes bytes{static_cast<unsigned char>(single ? 0xf3 : 0xf2)};
        rex(bytes, false, dst, src);
        bytes.insert(bytes.end(), {0x0f, static_cast<unsigned char>(base),
                                  static_cast<unsigned char>(modrm(3, dst, src))});
        return bytes;
    }
    if (op == "fuse_multiply_add") {
        if (mnemonic == "fma" || mnemonic == "fmul_add") {
            const auto type = text(get(payload, "type"));
            if (type != "f32" && type != "f64")
                throw std::invalid_argument("fma requires type f32 or f64");
            const auto contract = get(payload, "allow_contract");
            if (mnemonic == "fmul_add" && (!is(contract, MLVM_K_BOOL) || !contract->as.boolean))
                throw std::invalid_argument("fusing a multiply and add requires allow_contract: true");
            mnemonic = type == "f32" ? "vfmadd231ss" : "vfmadd231sd";
        }
        if (!one_of(mnemonic, {"vfmadd231ss", "vfmadd231sd"}))
            return {};
        require_operands(instruction, 3);
        require_feature(payload, options, "fma");
        return vex_register_instruction(numbered_register(args[0], "xmm", 16),
                                        numbered_register(args[1], "xmm", 16),
                                        numbered_register(args[2], "xmm", 16),
                                        1, mnemonic.ends_with("sd"), false, 0xb9);
    }
    if (op == "lower_fp16" || op == "lower_bfloat16") {
        if (op == "lower_fp16" && one_of(mnemonic, {"f16_to_f32", "vcvtph2ps"})) {
            mnemonic = "vcvtph2ps";
            require_operands(instruction, 2);
            require_feature(payload, options, "f16c");
            const bool ymm = lower(args[0]).starts_with("ymm");
            return vex_register_instruction(numbered_register(args[0], ymm ? "ymm" : "xmm", 16), 0,
                                            numbered_register(args[1], "xmm", 16), 1, false, ymm, 0x13);
        }
        if (op == "lower_bfloat16" && one_of(mnemonic, {"f32_to_bf16", "vcvtneps2bf16"})) {
            mnemonic = "vcvtneps2bf16";
            require_operands(instruction, 2);
            require_feature(payload, options, "avx512bf16");
            require_feature(payload, options, "avx512vl");
            // EVEX.128.F3.0F38.W0 with no masking, XMM0–XMM15.
            const auto dst = numbered_register(args[0], "xmm", 16);
            const auto src = numbered_register(args[1], "xmm", 16);
            const auto p0 = (dst < 8 ? 0x80 : 0) | (src < 8 ? 0x20 : 0) | 0x52;
            return {0x62, static_cast<unsigned char>(p0), 0x7e, 0x08, 0x72,
                    static_cast<unsigned char>(modrm(3, dst, src))};
        }
        return {};
    }

    if (op == "lower_popcnt" && mnemonic == "ctpop")
        mnemonic = "popcnt";
    if (op == "lower_bmi" && mnemonic == "and_not")
        mnemonic = "andn";
    if (op == "lower_bmi2" && mnemonic == "extract_bits")
        mnemonic = "pext";
    if (op == "lower_bmi2" && mnemonic == "deposit_bits")
        mnemonic = "pdep";
    const bool bmi1 = op == "lower_bmi" && mnemonic == "andn";
    const bool bmi2 = op == "lower_bmi2" && one_of(mnemonic, {"pdep", "pext"});
    const bool adx = op == "lower_adx" && one_of(mnemonic, {"adcx", "adox"});
    const bool popcnt = op == "lower_popcnt" && mnemonic == "popcnt";
    if (!bmi1 && !bmi2 && !adx && !popcnt)
        return {};
    require_feature(payload, options, bmi1 ? "bmi1" : bmi2 ? "bmi2" : adx ? "adx" : "popcnt");
    require_operands(instruction, bmi1 || bmi2 ? 3 : 2);
    const auto dst = x86_register(args[0]);
    std::vector<X86Register> registers;
    for (auto arg : args) {
        const auto reg = x86_register(arg);
        if (reg.width != dst.width || (arch == "x86" && (reg.width != 32 || reg.number >= 8)))
            throw std::invalid_argument("x86 operands must use matching registers in the target mode");
        registers.push_back(reg);
    }
    const bool wide = dst.width == 64;
    const auto src = registers.back().number;
    if (bmi1 || bmi2)
        return vex_register_instruction(dst.number, registers[1].number, src,
                                        bmi1 ? 0 : mnemonic == "pdep" ? 3 : 2,
                                        wide, false, bmi1 ? 0xf2 : 0xf5);
    Bytes bytes{static_cast<unsigned char>(mnemonic == "adcx" ? 0x66 : 0xf3)};
    rex(bytes, wide, dst.number, src);
    bytes.push_back(0x0f);
    if (adx)
        bytes.push_back(0x38);
    bytes.push_back(adx ? 0xf6 : 0xb8);
    bytes.push_back(static_cast<unsigned char>(modrm(3, dst.number, src)));
    return bytes;
}

Bytes riscv_extension(Text op, ExtensionInstruction &instruction, Json payload, Json options)
{
    auto &mnemonic = instruction.mnemonic;
    const auto &args = instruction.args;
    if (op == "lower_zc") {
        constexpr std::pair<Text, unsigned> unary[] = {
            {"c.zext.b", 0}, {"c.sext.b", 1}, {"c.zext.h", 2}, {"c.sext.h", 3}, {"c.not", 5}
        };
        if (mnemonic == "not")
            mnemonic = "c.not";
        const auto form = std::ranges::find(unary, mnemonic, &std::pair<Text, unsigned>::first);
        if (form == std::end(unary) && mnemonic != "c.mul")
            return {};
        require_feature(payload, options, "zcb");
        const auto compact = [](Text arg) {
            const auto reg = rv_register(arg);
            if (reg < 8 || reg > 15)
                throw std::invalid_argument("Zcb instruction requires a compact register (x8–x15)");
            return reg - 8;
        };
        const bool mul = mnemonic == "c.mul";
        require_operands(instruction, mul ? 2 : 1);
        if (mul)
            require_feature(payload, options, "zmmul");
        if (one_of(mnemonic, {"c.sext.b", "c.zext.h", "c.sext.h"}))
            require_feature(payload, options, "zbb");
        const auto word = (mul ? 0x9c41u | (compact(args[1]) << 2) : 0x9c61u | (form->second << 2)) |
                          (compact(args[0]) << 7);
        Bytes bytes;
        append_bytes(bytes, word, 2);
        return bytes;
    }
    if (op == "lower_address_generation" && mnemonic == "scaled_add") {
        const auto scale = int_field(payload, "scale", 0);
        if (scale != 2 && scale != 4 && scale != 8)
            throw std::invalid_argument("Zba scaled_add requires scale 2, 4, or 8");
        mnemonic = "sh" + std::to_string(std::countr_zero(static_cast<unsigned>(scale))) + "add";
    }
    if (op == "lower_clz_ctz") {
        if (mnemonic == "ctlz")
            mnemonic = "clz";
        if (mnemonic == "cttz")
            mnemonic = "ctz";
        if (!one_of(mnemonic, {"clz", "ctz", "clzw", "ctzw"}))
            return {};
    }
    struct Form { Text mnemonic; Text feature; unsigned base; bool unary; };
    // RISCV-Opdoes rv{,64}_zba, rv{,64}_zbb, rv_zbc and rv_zbs.
    constexpr Form forms[] = {
        {"sh1add", "zba", 0x20002033, false}, {"sh2add", "zba", 0x20004033, false},
        {"sh3add", "zba", 0x20006033, false}, {"add.uw", "zba", 0x0800003b, false},
        {"sh1add.uw", "zba", 0x2000203b, false}, {"sh2add.uw", "zba", 0x2000403b, false},
        {"sh3add.uw", "zba", 0x2000603b, false},
        {"andn", "zbb", 0x40007033, false}, {"orn", "zbb", 0x40006033, false},
        {"xnor", "zbb", 0x40004033, false}, {"clz", "zbb", 0x60001013, true},
        {"ctz", "zbb", 0x60101013, true}, {"cpop", "zbb", 0x60201013, true},
        {"clzw", "zbb", 0x6000101b, true}, {"ctzw", "zbb", 0x6010101b, true},
        {"cpopw", "zbb", 0x6020101b, true}, {"min", "zbb", 0x0a004033, false},
        {"minu", "zbb", 0x0a005033, false}, {"max", "zbb", 0x0a006033, false},
        {"maxu", "zbb", 0x0a007033, false}, {"rol", "zbb", 0x60001033, false},
        {"ror", "zbb", 0x60005033, false},
        {"clmul", "zbc", 0x0a001033, false}, {"clmulr", "zbc", 0x0a002033, false},
        {"clmulh", "zbc", 0x0a003033, false},
        {"bclr", "zbs", 0x48001033, false}, {"bext", "zbs", 0x48005033, false},
        {"binv", "zbs", 0x68001033, false}, {"bset", "zbs", 0x28001033, false},
    };
    const auto expected = op == "lower_address_generation" ? "zba" :
                          op == "lower_clz_ctz" ? "zbb" : op.substr(6);
    const auto form = std::ranges::find(forms, mnemonic, &Form::mnemonic);
    if (form == std::end(forms) || form->feature != expected)
        return {};
    require_feature(payload, options, form->feature);
    require_operands(instruction, form->unary ? 2 : 3);
    auto word = form->base | (rv_register(args[0]) << 7) | (rv_register(args[1]) << 15);
    if (!form->unary)
        word |= rv_register(args[2]) << 20;
    Bytes bytes;
    append_bytes(bytes, word, 4);
    return bytes;
}

Bytes fixed_extension(Text arch, Text op, ExtensionInstruction &instruction, Json payload, Json options)
{
    auto &mnemonic = instruction.mnemonic;
    const auto &args = instruction.args;
    std::uint32_t word;
    bool big = false;
    if (arch == "avr") {
        if (op == "lower_xmega" && one_of(mnemonic, {"eijmp", "eicall"})) {
            require_operands(instruction, 0);
            require_feature(payload, options, "eind");
            Bytes bytes;
            append_bytes(bytes, mnemonic == "eijmp" ? 0x9419 : 0x9519, 2);
            return bytes;
        }
        const auto base = encoding_base({{"xch", 0x9204}, {"las", 0x9205}, {"lac", 0x9206}, {"lat", 0x9207}},
                                        mnemonic);
        if (!base)
            return {};
        require_feature(payload, options, "rmw");
        require_operands(instruction, 2);
        if (lower(args[0]) != "z")
            throw std::invalid_argument("AVR read-modify-write requires unmodified Z addressing");
        Bytes bytes;
        append_bytes(bytes, base | (numbered_register(args[1], "r", 32) << 4), 2);
        return bytes;
    }
    if (arch == "arm32") {
        if (one_of(mnemonic, {"fadd", "fsub", "fmul"})) {
            const auto type = text(get(payload, "type"));
            if (type != "f32" && type != "f64")
                throw std::invalid_argument("VFP lowering requires type f32 or f64");
            mnemonic = "v" + mnemonic.substr(1) + "." + std::string(type);
        }
        if (!mnemonic.ends_with(".f32") && !mnemonic.ends_with(".f64"))
            return {};
        word = encoding_base({{"vadd", 0xee300a00}, {"vsub", 0xee300a40}, {"vmul", 0xee200a00}},
                             Text(mnemonic).substr(0, mnemonic.size() - 4));
        if (!word)
            return {};
        require_operands(instruction, 3);
        require_feature(payload, options, "vfp");
        const bool single = mnemonic.ends_with(".f32");
        const auto pack = [&](Text arg, unsigned high, unsigned low) {
            const auto reg = numbered_register(arg, single ? "s" : "d", 32);
            return single ? ((reg >> 1) << high) | ((reg & 1) << low)
                          : ((reg & 15) << high) | ((reg >> 4) << low);
        };
        word |= (single ? 0 : 0x100) | pack(args[0], 12, 22) | pack(args[1], 16, 7) | pack(args[2], 0, 5);
    } else if (arch == "ppc64") {
        const auto xo = encoding_base({{"lxsdx", 588}, {"lxvw4x", 780}, {"lxvd2x", 844}}, mnemonic);
        if (!xo)
            return {};
        require_operands(instruction, 3);
        require_feature(payload, options, "vsx");
        const auto xt = numbered_register(args[0], "vs", 64);
        const auto ra = numbered_register(args[1], "r", 32);
        const auto rb = numbered_register(args[2], "r", 32);
        word = (31u << 26) | ((xt & 31) << 21) | (ra << 16) | (rb << 11) | (xo << 1) | (xt >> 5);
        const auto order = text(get(payload, "endianness"), "big");
        if (order != "big" && order != "little")
            throw std::invalid_argument("PPC64 endianness must be big or little");
        big = order == "big";
    } else {
        if (mnemonic == "saturating_add")
            mnemonic = "adds";
        if (mnemonic == "saturating_add_unsigned")
            mnemonic = "adds.u";
        if (one_of(mnemonic, {"adds", "adds.u"}) && op != "lower_circular_addressing") {
            require_operands(instruction, 3);
            const auto dst = numbered_register(args[0], "d", 16);
            const auto src1 = numbered_register(args[1], "d", 16);
            const auto src2 = numbered_register(args[2], "d", 16);
            const auto fn = mnemonic == "adds" ? 2u : 3u;
            word = (dst << 28) | (fn << 20) | (src2 << 12) | (src1 << 8) | 0x0b;
        } else if (mnemonic == "ld.w" && op != "lower_saturation") {
            require_operands(instruction, 2);
            const auto dst = numbered_register(args[0], "d", 16);
            const auto address = args[1];
            const auto close = address.find("+c]");
            if (!address.starts_with('[') || close == Text::npos)
                throw std::invalid_argument("TriCore circular load address must use [aN+c]offset");
            const auto pair = numbered_register(address.substr(1, close - 1), "a", 16);
            const auto offset = rv_immediate(address.substr(close + 3), 10, true);
            if (pair & 1)
                throw std::invalid_argument("TriCore circular address register must be even");
            word = 0x05000029 | (dst << 8) | (pair << 12) | ((offset & 63) << 16) | ((offset >> 6) << 28);
        } else {
            return {};
        }
        require_feature(payload, options, "tricore-v2");
    }
    Bytes bytes;
    append_bytes(bytes, word, 4, big);
    return bytes;
}

Value lower_extension(Text arch, Text op, Json payload, Json options)
{
    const bool x86 = one_of(arch, {"amd64", "x86"}) && one_of(op, {
        "lower_vzeroupper", "lower_bmi", "lower_bmi2", "lower_adx", "fuse_multiply_add",
        "lower_x87", "lower_sse_fp", "lower_fp16", "lower_bfloat16", "lower_popcnt"});
    const bool rv = (arch == "riscv32" && op == "lower_zc") ||
        (arch == "riscv64" && one_of(op, {"lower_zba", "lower_address_generation",
                                        "lower_zbb", "lower_zbc", "lower_zbs", "lower_clz_ctz"}));
    const bool fixed = (arch == "arm32" && op == "lower_vfp") ||
        (arch == "avr" && one_of(op, {"lower_xmega", "lower_rmw"})) ||
        (arch == "ppc64" && op == "lower_vsx_loads") ||
        (arch == "tricore" && one_of(op, {"lower_v2", "lower_saturation", "lower_circular_addressing"}));
    if (!x86 && !rv && !fixed)
        return {};

    auto input = instructions_from(payload);
    if (input.empty())
        input = require_sequence(get(payload, "simd_ops"), "simd_ops");
    if (input.empty() && get(payload, "instruction"))
        input.push_back(get(payload, "instruction"));
    Value default_instruction;
    if (input.empty() && op == "lower_vzeroupper") {
        default_instruction = string("vzeroupper");
        input.push_back(default_instruction.get());
    }
    if (input.empty())
        throw std::invalid_argument(std::string(op) + " requires at least one selected instruction");
    auto instructions = array();
    Bytes all;
    std::string assembly;
    for (auto node : input) {
        auto item = extension_instruction(node);
        auto bytes = x86 ? x86_extension(arch, op, item, payload, options) :
                     rv ? riscv_extension(op, item, payload, options) :
                          fixed_extension(arch, op, item, payload, options);
        if (bytes.empty())
            throw std::invalid_argument(std::string(op) + ": unsupported instruction '" + item.mnemonic + "'");
        auto instruction = encoded_bytes(bytes);
        put(instruction.get(), "opcode", string(item.mnemonic));
        std::string line = item.mnemonic;
        auto args = array();
        for (auto arg : item.args) {
            line += args->as.array.len ? ", " : " ";
            line += arg;
            push(args.get(), string(arg));
        }
        put(instruction.get(), "operands", std::move(args));
        put(instruction.get(), "text", string(line));
        push(instructions.get(), std::move(instruction));
        assembly += line + '\n';
        all.insert(all.end(), bytes.begin(), bytes.end());
    }
    auto result = encoded_bytes(all);
    put(result.get(), "instructions", std::move(instructions));
    put(result.get(), "assembly", string(assembly));
    put(result.get(), "size", integer(all.size()));
    return result;
}

Value lower_btf(Json payload)
{
    const auto types = get(payload, "btf_types");
    if (!is(types, MLVM_K_ARRAY) || types->as.array.len > 0xfffff)
        throw std::invalid_argument("lower_btf requires a btf_types array within the BTF type-ID range");
    const auto order = text(get(payload, "endianness"), "little");
    if (order != "little" && order != "big")
        throw std::invalid_argument("BTF endianness must be little or big");
    const bool big = order == "big";
    Bytes type_bytes;
    Bytes str_bytes{0};
    std::map<Text, std::uint32_t> names;
    std::uint32_t id = 0;
    for (auto type : sequence(types)) {
        ++id;
        const auto kind = text(get(type, "kind"));
        const auto name_field = get(type, "name");
        if (name_field && !is(name_field, MLVM_K_STRING))
            throw std::invalid_argument("BTF type name must be a string");
        const auto name = text(name_field);
        const auto info = encoding_base({{"int", 1}, {"ptr", 2}, {"typedef", 8},
                                         {"volatile", 9}, {"const", 10}, {"restrict", 11}}, kind);
        if (!info)
            throw std::invalid_argument("unsupported BTF type kind: " + std::string(kind));
        if ((info == 1 || info == 8) != !name.empty())
            throw std::invalid_argument("BTF requires names for int and typedef, and no name for modifiers");

        std::uint32_t offset = 0;
        if (!name.empty()) {
            if (const auto found = names.find(name); found != names.end()) {
                offset = found->second;
            } else {
                constexpr size_t max_string_table = 0x1000000;
                if (str_bytes.size() >= max_string_table || name.size() >= max_string_table - str_bytes.size())
                    throw std::invalid_argument("BTF string table exceeds the supported offset range");
                offset = static_cast<std::uint32_t>(str_bytes.size());
                names.emplace(name, offset);
                str_bytes.insert(str_bytes.end(), name.begin(), name.end());
                str_bytes.push_back(0);
            }
        }

        const auto value = get(type, info == 1 ? "size" : "type");
        if (!is(value, MLVM_K_INTEGER))
            throw std::invalid_argument(info == 1 ? "BTF int requires integer size"
                                                  : "BTF derived type requires integer type ID");
        const auto size_or_type = value->as.integer;
        if (info == 1 ? (size_or_type < 1 || size_or_type > 16 ||
                         !std::has_single_bit(static_cast<unsigned>(size_or_type)))
                      : (size_or_type < 0 || size_or_type >= id))
            throw std::invalid_argument(info == 1 ? "BTF int size must be 1, 2, 4, 8, or 16 bytes"
                                                 : "BTF type ID must be void (0) or an earlier type");
        append_bytes(type_bytes, offset, 4, big);
        append_bytes(type_bytes, info << 24, 4, big);
        append_bytes(type_bytes, size_or_type, 4, big);
        if (info == 1) {
            const auto signed_field = get(type, "signed");
            if (signed_field && !is(signed_field, MLVM_K_BOOL))
                throw std::invalid_argument("BTF integer signed flag must be a boolean");
            const auto bits = static_cast<unsigned>(size_or_type) * 8;
            append_bytes(type_bytes, bits | (truth(signed_field) ? 1u << 24 : 0), 4, big);
        }
    }

    Bytes bytes;
    append_bytes(bytes, 0xeb9f, 2, big);
    append_bytes(bytes, 1, 1); // Version
    append_bytes(bytes, 0, 1); // Flags
    append_bytes(bytes, 24, 4, big);
    append_bytes(bytes, 0, 4, big);
    append_bytes(bytes, type_bytes.size(), 4, big);
    append_bytes(bytes, type_bytes.size(), 4, big);
    append_bytes(bytes, str_bytes.size(), 4, big);
    bytes.insert(bytes.end(), type_bytes.begin(), type_bytes.end());
    bytes.insert(bytes.end(), str_bytes.begin(), str_bytes.end());
    auto section = encoded_bytes(bytes);
    put(section.get(), "name", string(".BTF"));
    put(section.get(), "size", integer(bytes.size()));
    auto sections = array();
    push(sections.get(), std::move(section));
    auto result = object();
    put(result.get(), "sections", std::move(sections));
    put(result.get(), "type_count", integer(id));
    return result;
}

Value extension_operation(Text name, Text operation, Json payload, Json options)
{
    if (name == "bekern.arch.bpf_btf" && operation == "lower_btf")
        return lower_btf(payload);
    if (one_of(operation, {
            "manage_r9_policy", "manage_ptr_pairs", "classify_helper", "manage_hilo", "manage_toc",
            "manage_reg_windows", "pair_da_regs", "lower_frame_la", "lower_block_types"})) {
        // These operations describe a request under the catalog's target ABI.
        auto result = object();
        put(result.get(), "architecture", metadata(name));
        put(result.get(), "policy", string(operation));
        put(result.get(), "value", clone(payload));
        return result;
    }
    if (one_of(operation, {"pack_cr_fields", "pack_it_blocks", "encode_addr_modes",
                           "encode_indirect", "emit_delayed_cti"})) {
        auto instructions = array();
        for (auto item : instructions_from(payload))
            push(instructions.get(), clone(item));
        auto result = object();
        put(result.get(), "instructions", std::move(instructions));
        put(result.get(), "operation", string(operation));
        return result;
    }
    if (one_of(operation, {"emit_sections", "encode_control", "pack_jump_offsets"})) {
        const bool pack_jumps = operation == "pack_jump_offsets";
        const Text key = pack_jumps ? "relocations" : "sections";
        auto records = array();
        for (auto item : require_sequence(field(payload, key, pack_jumps ? get(payload, "jumps") : nullptr), key))
            push(records.get(), clone(item));
        auto result = object();
        put(result.get(), "count", integer(static_cast<Int>(records->as.array.len)));
        put(result.get(), key, std::move(records));
        return result;
    }
    if (operation == "emit_btf_sections") {
        const auto types = require_sequence(get(payload, "btf_types"), "btf_types");
        auto btf = object();
        auto btf_types = array();
        for (auto type : types)
            push(btf_types.get(), clone(type));
        put(btf.get(), "name", string(".BTF"));
        put(btf.get(), "types", std::move(btf_types));
        auto btf_ext = object();
        put(btf_ext.get(), "name", string(".BTF.ext"));
        put(btf_ext.get(), "types", array());
        auto sections = array();
        push(sections.get(), std::move(btf));
        push(sections.get(), std::move(btf_ext));
        auto result = object();
        put(result.get(), "sections", std::move(sections));
        put(result.get(), "count", integer(static_cast<Int>(types.size())));
        return result;
    }
    if (operation == "resolve_core_relocations") {
        // A relocation's target type or field cannot be resolved without
        // target BTF. Preserve the records and count those already resolved.
        auto relocations = array();
        Int resolved = 0;
        for (auto item : require_sequence(get(payload, "relocations"), "relocations")) {
            auto record = is(item, MLVM_K_OBJECT) ? clone(item) : object();
            if (!is(item, MLVM_K_OBJECT))
                put(record.get(), "value", clone(item));
            const auto prior = get(record.get(), "resolved");
            const bool known = is(prior, MLVM_K_BOOL) && prior->as.boolean;
            put(record.get(), "resolved", boolean(known));
            put(record.get(), "kind", string("CO-RE"));
            resolved += known;
            push(relocations.get(), std::move(record));
        }
        auto result = object();
        put(result.get(), "relocations", std::move(relocations));
        put(result.get(), "resolved", integer(resolved));
        return result;
    }
    if (operation == "predicate_guarded") {
        auto instructions = array();
        const auto predicate = string_field(payload, "predicate", "p0");
        for (auto item : require_sequence(get(payload, "simd_ops"), "simd_ops")) {
            auto entry = is(item, MLVM_K_OBJECT) ? clone(item) : object();
            if (!is(item, MLVM_K_OBJECT))
                put(entry.get(), "text", string(repr(item)));
            put(entry.get(), "predicate", string(predicate));
            push(instructions.get(), std::move(entry));
        }
        auto result = object();
        put(result.get(), "instructions", std::move(instructions));
        return result;
    }
    if (one_of(operation, {"insert_vzeroupper", "clean_upper_bits", "choose_compressed",
                           "manage_push_pop", "manage_streaming_mode", "manage_za_storage",
                           "manage_rampz", "manage_vscr", "manage_vsx_registers", "configure_msa_registers"})) {
        const bool clear_upper = one_of(operation, {"insert_vzeroupper", "clean_upper_bits"});
        const auto trigger = operation == "choose_compressed" ? "branch" :
                             operation == "manage_rampz" ? "load" : "call";
        const auto body = instructions_from(payload);
        auto instructions = array();
        auto decisions = array();
        bool changed = false;
        for (size_t i = 0; i < body.size(); ++i) {
            const auto item = body[i];
            if (!is(item, MLVM_K_STRING) && !is(item, MLVM_K_OBJECT))
                throw std::invalid_argument("instructions must contain strings or objects");
            const auto opcode = is(item, MLVM_K_STRING) ? std::string(first_token(text(item))) :
                string_field(item, "opcode", string_field(item, "op", text(get(item, "name"))));
            if (opcode == trigger) {
                auto decision = object();
                put(decision.get(), "site", integer(static_cast<Int>(i)));
                put(decision.get(), "action", string(clear_upper ? "vzeroupper" : operation));
                push(decisions.get(), std::move(decision));
                changed = true;
                if (clear_upper) {
                    auto instruction = object();
                    put(instruction.get(), "opcode", string("vzeroupper"));
                    put(instruction.get(), "reason", string(operation));
                    push(instructions.get(), std::move(instruction));
                }
            }
            push(instructions.get(), clone(item));
        }
        auto result = object();
        put(result.get(), "instructions", std::move(instructions));
        put(result.get(), "decisions", std::move(decisions));
        put(result.get(), "changed", boolean(changed));
        put(result.get(), "policy", string(operation));
        return result;
    }
    if (operation == "materialize_large_imm") {
        const auto constraints = get(payload, "target_constraints");
        const auto max_imm = constraints && !is(constraints, MLVM_K_OBJECT) ? 0x7fffffff :
            as_int(field(constraints, "max_immediate", get(options, "max_immediate")), "max_immediate", 0x7fffffff);
        if (max_imm < 0)
            throw std::invalid_argument("max_immediate must be non-negative");
        auto instructions = array();
        auto diagnostics = array();
        bool changed = false;
        for (auto item : instructions_from(payload)) {
            auto instruction = clone(item);
            if (const auto immediate = get(item, "immediate")) {
                const auto value = as_int(immediate, "immediate");
                if (value < -max_imm || value > max_imm) {
                    put(instruction.get(), "lowered", boolean(true));
                    put(instruction.get(), "materialized", boolean(true));
                    auto diagnostic = object();
                    put(diagnostic.get(), "severity", string("note"));
                    put(diagnostic.get(), "code", string("large-immediate"));
                    put(diagnostic.get(), "instruction", clone(field(item, "opcode", get(item, "op"))));
                    push(diagnostics.get(), std::move(diagnostic));
                    changed = true;
                }
            }
            push(instructions.get(), std::move(instruction));
        }
        auto result = object();
        put(result.get(), "instructions", std::move(instructions));
        put(result.get(), "changed", boolean(changed));
        put(result.get(), "diagnostics", std::move(diagnostics));
        return result;
    }
    return {};
}

Value call_operation(Text operation, Json payload)
{
    if (!one_of(operation, {"lower_call", "emit_call_seq", "emit_call_rv", "emit_interwork", "lower_return"}))
        return {};
    const auto target = string_field(payload, "target", string_field(payload, "callee", ""));
    auto args = array();
    for (auto arg : require_sequence(field(payload, "args", get(payload, "arguments")), "args"))
        push(args.get(), clone(arg));
    auto instruction = object();
    put(instruction.get(), "opcode", string(operation == "lower_return" ? "ret" : "call"));
    put(instruction.get(), "target", string(target));
    put(instruction.get(), "args", std::move(args));
    auto instructions = array();
    push(instructions.get(), std::move(instruction));
    auto result = object();
    put(result.get(), "instructions", std::move(instructions));
    put(result.get(), "target", string(target));
    return result;
}

} // namespace

Value architecture(std::string_view name, std::string_view operation,
                   const mlvm_k_value *payload, const mlvm_k_value *options)
{
    constexpr Text prefix = "bekern.arch.";
    if (!name.starts_with(prefix))
        return {};
    const auto module = name.substr(prefix.size());
    if (module.ends_with("_binformat") || module.starts_with("bfd_"))
        return {};
    if (!is(payload, MLVM_K_OBJECT))
        throw std::invalid_argument("payload must be an object");
    const auto arch = architecture_of(module);
    if (auto result = lower_extension(arch, operation, payload, options))
        return result;
    if (auto result = vector_operation(module, operation, payload, options))
        return result;
    if (auto result = abi_operation(name, arch, operation, payload))
        return result;
    if (auto result = compute_operation(arch, operation, payload))
        return result;
    if (auto result = encode_operation(name, arch, operation, payload))
        return result;
    if (auto result = call_operation(operation, payload))
        return result;
    return extension_operation(name, operation, payload, options);
}

} // namespace mlvm::bekern::detail
