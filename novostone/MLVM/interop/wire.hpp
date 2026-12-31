#pragma once

#include "linking.hpp"
#include "../../../third_party/openaipp/third_party/nlohmann-json/single_include/nlohmann/json.hpp"

#include <cmath>

namespace mlvm::ilkern::detail::interop_kernels {

using Json = nlohmann::json;
constexpr size_t wire_size_limit = 16 * 1024 * 1024;
constexpr unsigned wire_depth_limit = 64;

inline Json encode_json(Node input, unsigned depth = 0)
{
    if (!input || depth > wire_depth_limit)
        throw std::invalid_argument("missing JSON value or exceeded maximum nesting");
    switch (input->kind) {
    case MLVM_K_NULL: return nullptr;
    case MLVM_K_BOOL: return static_cast<bool>(input->as.boolean);
    case MLVM_K_INTEGER: return input->as.integer;
    case MLVM_K_NUMBER:
        if (!std::isfinite(input->as.number))
            throw std::invalid_argument("nonfinite numeric value is outside the JSON data model");
        return input->as.number;
    case MLVM_K_STRING: return input->as.string;
    case MLVM_K_ARRAY: {
        Json result = Json::array();
        for (auto item : items(input))
            result.push_back(encode_json(item, depth + 1));
        return result;
    }
    case MLVM_K_OBJECT: {
        Json result = Json::object();
        for (size_t i = 0; i < input->as.object.len; ++i)
            result[input->as.object.keys[i]] = encode_json(input->as.object.values[i], depth + 1);
        return result;
    }
    }
    throw std::invalid_argument("unsupported JSON value");
}

inline Value decode_json(const Json &input)
{
    if (input.is_null())
        return clone(nullptr);
    if (input.is_boolean())
        return boolean(input.get<bool>());
    if (input.is_number_unsigned()) {
        const auto numeric = input.get<unsigned long long>();
        if (numeric > static_cast<unsigned long long>(std::numeric_limits<long long>::max()))
            throw std::invalid_argument("JSON integer exceeds the MLVM i64 range");
        return integer(static_cast<long long>(numeric));
    }
    if (input.is_number_integer())
        return integer(input.get<long long>());
    if (input.is_number_float())
        return owned(mlvm_k_number(input.get<double>()));
    if (input.is_string())
        return string(input.get_ref<const std::string &>());
    if (input.is_array()) {
        auto result = array();
        for (const auto &item : input)
            push(result.get(), decode_json(item));
        return result;
    }
    auto result = object();
    for (auto it = input.begin(); it != input.end(); ++it)
        put(result.get(), it.key(), decode_json(it.value()));
    return result;
}

inline Value parse_json(Text wire)
{
    if (wire.size() > wire_size_limit)
        throw std::invalid_argument("JSON wire message exceeds 16 MiB");
    std::vector<std::set<std::string>> keys;
    const auto validate = [&](int depth, Json::parse_event_t event, Json &parsed) {
        if (static_cast<unsigned>(depth) > wire_depth_limit)
            throw std::invalid_argument("JSON wire message exceeds the supported nesting limit");
        switch (event) {
        case Json::parse_event_t::object_start: keys.emplace_back(); break;
        case Json::parse_event_t::object_end: keys.pop_back(); break;
        case Json::parse_event_t::key:
            if (!keys.back().insert(parsed.get<std::string>()).second)
                throw std::invalid_argument("JSON wire message contains a duplicate object key");
            break;
        default: break;
        }
        return true;
    };
    try {
        return decode_json(Json::parse(wire.begin(), wire.end(), validate));
    } catch (const Json::exception &error) {
        throw std::invalid_argument("invalid JSON wire message: " + std::string(error.what()));
    }
}

inline Value to_wire(Node value)
{
    try {
        const auto wire = encode_json(value).dump();
        if (wire.size() > wire_size_limit)
            throw std::invalid_argument("JSON wire message exceeds 16 MiB");
        return string(wire);
    } catch (const Json::exception &error) {
        throw std::invalid_argument("cannot encode JSON wire message: " + std::string(error.what()));
    }
}

inline mlvm_k_kind schema_type(Text type)
{
    constexpr std::pair<Text, mlvm_k_kind> types[]{
        {"null", MLVM_K_NULL}, {"bool", MLVM_K_BOOL}, {"i64", MLVM_K_INTEGER},
        {"f64", MLVM_K_NUMBER}, {"string", MLVM_K_STRING}, {"array", MLVM_K_ARRAY},
        {"object", MLVM_K_OBJECT}
    };
    const auto match = std::ranges::find(types, type, &std::pair<Text, mlvm_k_kind>::first);
    if (match == std::end(types))
        throw std::invalid_argument("unsupported wire schema type: " + std::string(type));
    return match->second;
}

struct WireSchema {
    Node descriptor;
    Text id;
    long long version;
    mlvm_k_kind kind;

    explicit WireSchema(Node node)
        : descriptor(node), id(name(node, "id")), version(nonnegative(node, "version")),
          kind(schema_type(name(node, "type")))
    {
        if (!version)
            throw std::invalid_argument("schema version must be positive");
        if (const auto fields = get(node, "fields")) {
            if (kind != MLVM_K_OBJECT || fields->kind != MLVM_K_OBJECT)
                throw std::invalid_argument("fields requires an object schema and field type map");
            for (size_t i = 0; i < fields->as.object.len; ++i) {
                if (!fields->as.object.keys[i][0])
                    throw std::invalid_argument("wire schema field names must be nonempty");
                schema_type(text(fields->as.object.values[i]));
            }
        }
    }

    void check(Node value) const
    {
        if (!interop_kernels::kind(value, kind))
            throw std::invalid_argument("wire value does not match schema type");
        if (const auto fields = get(descriptor, "fields")) {
            if (value->as.object.len != fields->as.object.len)
                throw std::invalid_argument("wire value does not match schema fields");
            for (size_t i = 0; i < fields->as.object.len; ++i)
                if (!interop_kernels::kind(get(value, fields->as.object.keys[i]),
                                           schema_type(text(fields->as.object.values[i]))))
                    throw std::invalid_argument("wire value has a missing or mistyped schema field");
        }
    }
};

inline Value serialization(Text op, Node source)
{
    const WireSchema schema(object_field(source, "schema"));
    auto output = object();
    if (op == "register_schema") {
        const auto old_registry = get(source, "registry");
        if (old_registry && !kind(old_registry, MLVM_K_OBJECT))
            throw std::invalid_argument("schema registry must be an object");
        auto registry = old_registry ? clone(old_registry) : object();
        const auto prior = get(registry.get(), schema.id);
        if (prior && !kind(prior, MLVM_K_OBJECT))
            throw std::invalid_argument("schema registry versions must be an object");
        auto versions = prior ? clone(prior) : object();
        const auto version = std::to_string(schema.version);
        if (get(versions.get(), version))
            throw std::invalid_argument("schema version is already registered");
        put(versions.get(), version, clone(schema.descriptor));
        put(registry.get(), schema.id, std::move(versions));
        put(output.get(), "registry", std::move(registry));
        return output;
    }
    if (op == "check_version") {
        put(output.get(), "compatible", boolean(name(source, "id") == schema.id &&
                                                nonnegative(source, "version") == schema.version));
        return output;
    }
    if (op == "encode_value") {
        const auto value = get(source, "value");
        schema.check(value);
        auto message = object();
        put(message.get(), "id", string(schema.id));
        put(message.get(), "version", integer(schema.version));
        put(message.get(), "value", clone(value));
        put(output.get(), "wire", to_wire(message.get()));
    } else {
        const auto message = parse_json(name(source, "wire"));
        if (name(message.get(), "id") != schema.id ||
            nonnegative(message.get(), "version") != schema.version)
            throw std::invalid_argument("wire schema ID or version mismatch");
        const auto value = get(message.get(), "value");
        schema.check(value);
        put(output.get(), "value", clone(value));
    }
    put(output.get(), "id", string(schema.id));
    put(output.get(), "version", integer(schema.version));
    return output;
}

inline void check_rpc_request(Node call)
{
    if (text(get(call, "jsonrpc")) != "2.0")
        throw std::invalid_argument("IPC request is not JSON-RPC 2.0");
    const auto method = name(call, "method");
    if (method.starts_with("rpc.") || method.find_first_of("\r\n") != Text::npos)
        throw std::invalid_argument("JSON-RPC method name is reserved or invalid");
    const auto params = get(call, "params");
    if (params && !kind(params, MLVM_K_ARRAY) && !kind(params, MLVM_K_OBJECT))
        throw std::invalid_argument("JSON-RPC params must be an array or object");
    const auto id = get(call, "id");
    if (id && !kind(id, MLVM_K_INTEGER) && !kind(id, MLVM_K_STRING))
        throw std::invalid_argument("IPC request ID must be an i64 or string");
    if (get(call, "result") || get(call, "error"))
        throw std::invalid_argument("JSON-RPC request cannot contain result or error");
}

inline Value ipc(Text op, Node source)
{
    auto value = object();
    if (op == "encode_response") {
        const auto input = object_field(source, "response");
        const auto id = get(input, "id");
        const auto result = get(input, "result");
        const auto error = get(input, "error");
        if ((!kind(id, MLVM_K_STRING) && !kind(id, MLVM_K_INTEGER) && !kind(id, MLVM_K_NULL)) ||
            (!!result == !!error))
            throw std::invalid_argument("JSON-RPC response requires an ID and exactly one of result or error");
        if (error && (!kind(get(error, "code"), MLVM_K_INTEGER) || !kind(get(error, "message"), MLVM_K_STRING)))
            throw std::invalid_argument("JSON-RPC error requires integer code and string message");
        auto response = clone(input);
        put(response.get(), "jsonrpc", string("2.0"));
        put(value.get(), "wire", to_wire(response.get()));
        return value;
    }
    Value call;
    if (op == "decode_request" || (op == "route_call" && get(source, "wire"))) {
        call = parse_json(name(source, "wire"));
    } else {
        call = clone(object_field(source, "call"));
        if (!get(call.get(), "jsonrpc"))
            put(call.get(), "jsonrpc", string("2.0"));
    }
    check_rpc_request(call.get());
    if (op == "encode_request") {
        put(value.get(), "wire", to_wire(call.get()));
    } else {
        if (op == "route_call") {
            const auto routes = object_field(source, "routes");
            const auto route = get(routes, name(call.get(), "method"));
            if (!route)
                throw std::invalid_argument("JSON-RPC method has no configured route");
            put(value.get(), "endpoint", string(name(route, "endpoint")));
        }
        put(value.get(), "call", std::move(call));
    }
    return value;
}

} // namespace mlvm::ilkern::detail::interop_kernels
