#include "sequentir/serialization.hpp"
#include "sequentir/analysis.hpp"
#include "mortarstone/Moonpie/third_party/cereal/include/cereal/external/rapidjson/document.h"
#include "mortarstone/Moonpie/third_party/cereal/include/cereal/external/rapidjson/error/en.h"
#include "mortarstone/Moonpie/third_party/cereal/include/cereal/external/rapidjson/memorystream.h"
#include "mortarstone/Moonpie/third_party/cereal/include/cereal/external/rapidjson/writer.h"
#include <algorithm>
#include <cstdint>
#include <limits>

namespace sequentir {
namespace {
namespace json = CEREAL_RAPIDJSON_NAMESPACE;

// Program -> functions -> function -> joins -> join -> cuts -> cut ->
// into -> type. Reject deeper input before building the nested value.
constexpr std::size_t json_depth_limit = 9;

class BoundedDocument : public json::Document {
public:
    bool StartObject() { enter(); return json::Document::StartObject(); }
    bool StartArray() { enter(); return json::Document::StartArray(); }
    bool EndObject(json::SizeType size) { --depth_; return json::Document::EndObject(size); }
    bool EndArray(json::SizeType size) { --depth_; return json::Document::EndArray(size); }

private:
    std::size_t depth_ = 0;
    void enter() {
        if (++depth_ > json_depth_limit) throw Error("JSON nesting exceeds 9 levels");
    }
};

class JsonObject {
public:
    JsonObject(const json::Value& value, const char* name, json::SizeType members)
        : value_(value), name_(name) {
        // All schema fields are required. Count plus individual lookups
        // rejects unknown and duplicate keys, including escaped duplicates.
        if (!value_.IsObject() || value_.MemberCount() != members)
            throw Error(std::string("JSON: unexpected fields in ") + name_);
    }

    const json::Value& operator[](const char* name) const {
        const auto field = value_.FindMember(name);
        if (field == value_.MemberEnd())
            throw Error(std::string("JSON: missing field ") + name_ + "." + name);
        return field->value;
    }

private:
    const json::Value& value_;
    const char* name_;
};

std::string_view string_view(const json::Value& value) {
    if (!value.IsString()) throw Error("JSON: expected string");
    return {value.GetString(), value.GetStringLength()};
}

std::string read_string(const json::Value& value) {
    return std::string(string_view(value));
}

template<class Read>
auto read_array(const json::Value& value, Read read) {
    if (!value.IsArray()) throw Error("JSON: expected array");
    std::vector<decltype(read(value))> elements;
    // Let capacity grow with the number of valid elements decoded. A large
    // malformed array must not allocate a Program vector of its claimed size.
    for (const auto& element : value.GetArray()) elements.push_back(read(element));
    return elements;
}

Type read_type(const json::Value& value) {
    const JsonObject object(value, "type", 2);
    auto storage = string_view(object["storage"]);
    auto usage = string_view(object["usage"]);
    if (storage != "u32" && storage != "bool") throw Error("JSON: unknown type storage");
    if (usage == "unrestricted") return Type::parse(std::string(storage));
    if (usage == "affine") return Type::parse("aff:" + std::string(storage));
    if (usage == "linear") return Type::parse("lin:" + std::string(storage));
    throw Error("JSON: unknown type usage");
}

Binding read_binding(const json::Value& value) {
    const JsonObject object(value, "binding", 2);
    return {read_string(object["name"]), read_type(object["type"])};
}

Operand read_operand(const json::Value& value) {
    return {read_string(value)};
}

Cut read_cut(const json::Value& value) {
    const JsonObject object(value, "cut", 3);
    return {read_string(object["op"]), read_array(object["args"], read_operand),
            read_binding(object["into"])};
}

Edge read_edge(const json::Value& value) {
    const JsonObject object(value, "edge", 2);
    return {read_string(object["target"]), read_array(object["args"], read_operand)};
}

Transfer read_transfer(const json::Value& value) {
    if (!value.IsObject()) throw Error("JSON: expected transfer object");
    const auto kind_field = value.FindMember("kind");
    if (kind_field == value.MemberEnd()) throw Error("JSON: missing field transfer.kind");
    const auto kind = string_view(kind_field->value);
    if (kind == "return") {
        const JsonObject object(value, "return transfer", 2);
        return {Transfer::Kind::ret, read_operand(object["value"]), {}, {}};
    }
    if (kind == "jump") {
        const JsonObject object(value, "jump transfer", 2);
        return {Transfer::Kind::jump, {}, read_edge(object["target"]), {}};
    }
    if (kind == "branch") {
        const JsonObject object(value, "branch transfer", 4);
        return {Transfer::Kind::branch, read_operand(object["condition"]),
                read_edge(object["yes"]), read_edge(object["no"])};
    }
    throw Error("JSON: unknown transfer kind");
}

Join read_join(const json::Value& value) {
    const JsonObject object(value, "join", 4);
    return {read_string(object["name"]), read_array(object["params"], read_binding),
            read_array(object["cuts"], read_cut), read_transfer(object["exit"])};
}

Function read_function(const json::Value& value) {
    const JsonObject object(value, "function", 3);
    return {read_string(object["name"]), read_type(object["result"]),
            read_array(object["joins"], read_join)};
}

External read_external(const json::Value& value) {
    const JsonObject object(value, "external", 6);
    return {read_string(object["name"]), read_string(object["c_symbol"]),
            read_string(object["python_module"]), read_string(object["python_symbol"]),
            read_array(object["args"], read_type), read_type(object["result"])};
}

class JsonBuffer {
public:
    using Ch = char;
    explicit JsonBuffer(std::size_t limit) : limit_(limit) {}
    void Put(char c) {
        if (bytes.size() == limit_) throw Error("JSON output exceeds limit");
        bytes.push_back(c);
    }
    void Flush() {}

    std::string bytes;

private:
    std::size_t limit_;
};

class JsonWriter {
public:
    explicit JsonWriter(std::size_t limit) : buffer_(limit), writer_(buffer_) {}

    std::string write(const Program& p) {
        writer_.StartObject();
        writer_.Key("version"); writer_.Uint(1);
        writer_.Key("externals"); array(p.externals);
        writer_.Key("functions"); array(p.functions);
        writer_.EndObject();
        return std::move(buffer_.bytes);
    }

    std::string write(const std::vector<FunctionFlow>& functions) {
        writer_.StartObject();
        writer_.Key("functions"); array(functions);
        writer_.EndObject();
        return std::move(buffer_.bytes);
    }

private:
    JsonBuffer buffer_;
    json::Writer<JsonBuffer, json::UTF8<>, json::UTF8<>, json::CrtAllocator,
                 json::kWriteValidateEncodingFlag> writer_;

    void string(std::string_view value) {
        if (value.size() > json_document_limit) throw Error("JSON output exceeds limit");
        if (!writer_.String(value.data(), static_cast<json::SizeType>(value.size())))
            throw Error("JSON output contains invalid UTF-8");
    }

    template<class T>
    void array(const std::vector<T>& values) {
        writer_.StartArray();
        for (const auto& value : values) item(value);
        writer_.EndArray();
    }

    void item(const Type& type) {
        writer_.StartObject();
        writer_.Key("storage"); string(type.boolean() ? "bool" : "u32");
        writer_.Key("usage");
        switch (type.usage) {
        case Usage::unrestricted: string("unrestricted"); break;
        case Usage::affine: string("affine"); break;
        case Usage::linear: string("linear"); break;
        }
        writer_.EndObject();
    }

    void item(const Binding& binding) {
        writer_.StartObject();
        writer_.Key("name"); string(binding.name);
        writer_.Key("type"); item(binding.type);
        writer_.EndObject();
    }

    void item(const Operand& operand) { string(operand.text); }

    void item(const Cut& cut) {
        writer_.StartObject();
        writer_.Key("op"); string(cut.op);
        writer_.Key("args"); array(cut.args);
        writer_.Key("into"); item(cut.into);
        writer_.EndObject();
    }

    void item(const Edge& edge) {
        writer_.StartObject();
        writer_.Key("target"); string(edge.target);
        writer_.Key("args"); array(edge.args);
        writer_.EndObject();
    }

    void item(const Transfer& transfer) {
        writer_.StartObject();
        writer_.Key("kind");
        switch (transfer.kind) {
        case Transfer::Kind::ret:
            string("return");
            writer_.Key("value"); item(transfer.value);
            break;
        case Transfer::Kind::jump:
            string("jump");
            writer_.Key("target"); item(transfer.yes);
            break;
        case Transfer::Kind::branch:
            string("branch");
            writer_.Key("condition"); item(transfer.value);
            writer_.Key("yes"); item(transfer.yes);
            writer_.Key("no"); item(transfer.no);
            break;
        }
        writer_.EndObject();
    }

    void item(const Join& join) {
        writer_.StartObject();
        writer_.Key("name"); string(join.name);
        writer_.Key("params"); array(join.params);
        writer_.Key("cuts"); array(join.cuts);
        writer_.Key("exit"); item(join.exit);
        writer_.EndObject();
    }

    void item(const Function& function) {
        writer_.StartObject();
        writer_.Key("name"); string(function.name);
        writer_.Key("result"); item(function.result);
        writer_.Key("joins"); array(function.joins);
        writer_.EndObject();
    }

    void item(const External& external) {
        writer_.StartObject();
        writer_.Key("name"); string(external.name);
        writer_.Key("c_symbol"); string(external.c_symbol);
        writer_.Key("python_module"); string(external.python_module);
        writer_.Key("python_symbol"); string(external.python_symbol);
        writer_.Key("args"); array(external.args);
        writer_.Key("result"); item(external.result);
        writer_.EndObject();
    }

    void item(std::size_t index) { writer_.Uint64(index); }

    void item(const JoinFlow& join) {
        writer_.StartObject();
        writer_.Key("name"); string(join.name);
        writer_.Key("successors"); array(join.successors);
        writer_.Key("predecessors"); array(join.predecessors);
        writer_.Key("reachable"); writer_.Bool(join.reachable);
        writer_.Key("immediate_dominator");
        if (join.immediate_dominator) item(*join.immediate_dominator);
        else writer_.Null();
        writer_.EndObject();
    }

    void item(const FunctionFlow& function) {
        writer_.StartObject();
        writer_.Key("name"); string(function.name);
        writer_.Key("joins"); array(function.joins);
        writer_.EndObject();
    }
};
}

std::string serialize_binary(const Program& p, std::size_t max_bytes) {
    if (max_bytes < binary_header_size) throw Error("binary output exceeds limit");
    auto text = serialize(p);
    if (text.size() > binary_payload_limit) throw Error("binary payload exceeds 8 MiB");
    if (text.size() > max_bytes - binary_header_size)
        throw Error("binary output exceeds limit");
    if constexpr (sizeof(std::size_t) > sizeof(std::uint64_t)) {
        if (text.size() > std::numeric_limits<std::uint64_t>::max())
            throw Error("binary payload too large");
    }
    auto size = static_cast<std::uint64_t>(text.size());
    std::string result("SQIR", 4);
    for (int shift = 56; shift >= 0; shift -= 8)
        result.push_back(static_cast<char>((size >> shift) & 0xff));
    result += text;
    return result;
}

Program deserialize_binary(std::string_view data, std::size_t max_bytes) {
    if (data.size() > max_bytes) throw Error("binary input exceeds limit");
    if (data.size() < binary_header_size) throw Error("truncated binary header");
    if (data.substr(0, 4) != "SQIR") throw Error("invalid binary magic");
    std::uint64_t length = 0;
    for (std::size_t i = 4; i < binary_header_size; ++i)
        length = (length << 8) | static_cast<unsigned char>(data[i]);
    if (length != data.size() - binary_header_size)
        throw Error("binary payload length mismatch");
    // parse() enforces its own 8 MiB limit and verifies the resulting program.
    // Check first to avoid copying an oversized payload.
    if (length > binary_payload_limit) throw Error("binary payload exceeds 8 MiB");
    return parse(std::string(data.substr(binary_header_size)));
}

std::string serialize_json(const Program& p, std::size_t max_bytes) {
    verify(p);
    return JsonWriter(std::min(max_bytes, json_document_limit)).write(p);
}

Program deserialize_json(std::string_view data, std::size_t max_bytes) {
    if (data.size() > std::min(max_bytes, json_document_limit))
        throw Error("JSON input exceeds limit");
    if (data.empty() || data.find('\0') != std::string_view::npos)
        throw Error("JSON input is empty or contains a NUL byte");
    BoundedDocument document;
    auto load = [&](json::Document&) {
        json::MemoryStream input(data.data(), data.size());
        json::Reader reader;
        auto result = reader.Parse<json::kParseValidateEncodingFlag>(input, document);
        if (!result)
            throw Error("JSON at byte " + std::to_string(result.Offset()) + ": " +
                        json::GetParseError_En(result.Code()));
        return true;
    };
    document.Populate(load);

    const JsonObject root(document, "program", 3);
    const auto& version = root["version"];
    if (!version.IsUint() || version.GetUint() != 1) throw Error("JSON: expected version 1");
    Program p{read_array(root["externals"], read_external),
              read_array(root["functions"], read_function)};
    verify(p);
    return p;
}

std::string control_flow_json(const Program& p) {
    return JsonWriter(json_document_limit).write(analyze_control_flow(p));
}
}
