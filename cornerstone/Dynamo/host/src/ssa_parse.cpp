#include "json_integer.hpp"
#include "ssa_json.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace dynamo {
namespace {

namespace code = detail::input_code;
namespace limit = detail::input_limit;

[[noreturn]] void malformed(std::string_view code, const std::string &path, const std::string &message)
{
    detail::reject_input(code, path + ": " + message);
}

void check_members(const Json::Value &value, const std::string &path,
                   std::initializer_list<std::string_view> required,
                   std::initializer_list<std::string_view> optional = {})
{
    if (!value.isObject())
        malformed(code::invalid_root, path, "expected an object");
    for (const auto &key : value.getMemberNames()) {
        if (std::ranges::find(required, key) == required.end() &&
            std::ranges::find(optional, key) == optional.end()) {
            Json::StreamWriterBuilder writer;
            writer["indentation"] = "";
            malformed(code::unknown_field, path,
                      "unexpected member " + Json::writeString(writer, Json::Value(key)));
        }
    }
    for (auto name : required) {
        if (!value.isMember(name.data(), name.data() + name.size()))
            malformed(code::missing_field, path + "." + std::string(name), "missing required member");
    }
}

std::string read_string(const Json::Value &value, const std::string &path)
{
    if (!value.isString())
        malformed(code::invalid_name, path, "expected a string");
    auto text = value.asString();
    if (text.empty() || text.find('\0') != std::string::npos)
        malformed(code::invalid_name, path, "expected a nonempty string without NUL");
    // Names become map keys, diagnostics and serialized identifiers; bound them
    // before anything allocates per-character state.
    if (text.size() > limit::name_bytes)
        malformed(code::too_large, path,
                  "name exceeds " + std::to_string(limit::name_bytes) + " bytes");
    return text;
}

// The closed type set of dynamo.ssa-program.v1: i1, i8, i16, i32 and i64. A
// width of zero, a negative width, an unsupported width or an unparsable type
// name is refused here rather than reaching normalization or certificate
// generation.
std::string read_type(const Json::Value &value, const std::string &path)
{
    const auto text = read_string(value, path);
    if (text == "i1" || text == "i8" || text == "i16" || text == "i32" || text == "i64")
        return text;
    malformed(code::invalid_width, path, "unsupported width in type " + text);
}

// The closed operation set of the supported SSA subset, with the operand and
// target counts accepted for each. Unknown names and wrong arities are input
// errors, not something later stages should have to diagnose.
struct OpShape {
    std::string_view name;
    std::size_t min_args, max_args, targets;
};

const OpShape *operation_shape(std::string_view name)
{
    static constexpr OpShape ops[] = {
        {"const", 1, 1, 0}, {"copy", 1, 1, 0},
        {"add", 2, 2, 0}, {"sub", 2, 2, 0}, {"mul", 2, 2, 0},
        {"eq", 2, 2, 0}, {"phi", 0, 0, 0},
        {"jump", 0, 0, 1}, {"branch", 1, 1, 2}, {"ret", 0, 1, 0},
    };
    for (const auto &op : ops)
        if (op.name == name) return &op;
    return nullptr;
}

template <class Parse>
auto read_array(const Json::Value &value, const std::string &path, Parse parse,
                std::size_t maximum)
{
    if (!value.isArray())
        malformed(code::invalid_root, path, "expected an array");
    if (value.size() > maximum)
        malformed(code::too_large, path,
                  "array exceeds " + std::to_string(maximum) + " entries");
    std::vector<std::invoke_result_t<Parse, const Json::Value &, const std::string &>> items;
    items.reserve(value.size());
    for (Json::ArrayIndex i = 0; i < value.size(); ++i)
        items.push_back(parse(value[i], path + "[" + std::to_string(i) + "]"));
    return items;
}

class ProgramReader {
public:
    explicit ProgramReader(std::string_view source) : source_(source) {}

    SsaProgram program(const Json::Value &value) const
    {
        check_members(value, "$", {"protocol", "ir", "entry", "parameters", "blocks"});
        if (read_string(value["protocol"], "$.protocol") != "dynamo.ssa-program.v1")
            malformed(code::invalid_protocol, "$.protocol", "expected dynamo.ssa-program.v1");
        SsaProgram program{
            read_string(value["ir"], "$.ir"),
            read_string(value["entry"], "$.entry"),
            read_array(value["parameters"], "$.parameters", parameter, limit::variables),
            {},
        };
        program.blocks = read_array(value["blocks"], "$.blocks",
                                    [this](const auto &item, const auto &path) {
                                        return block(item, path);
                                    },
                                    limit::blocks);
        std::size_t records = program.parameters.size();
        for (const auto &block : program.blocks) {
            // Subtract before adding so the sum cannot overflow.
            if (block.instructions.size() > limit::nodes - std::min(records, limit::nodes))
                malformed(code::too_large, "$.blocks",
                          "program exceeds the limit of " + std::to_string(limit::nodes) +
                              " parameters and instructions combined");
            records += block.instructions.size();
        }
        if (records > limit::nodes)
            malformed(code::too_large, "$.blocks",
                      "program exceeds the limit of " + std::to_string(limit::nodes) +
                          " parameters and instructions combined");
        return program;
    }

private:
    std::int64_t integer(const Json::Value &value, const std::string &path) const
    {
        return detail::require_json_integer(value, source_, path);
    }

    SsaOperand operand(const Json::Value &value, const std::string &path) const
    {
        if (value.isString())
            return {read_string(value, path), {}};
        if (!value.isObject())
            malformed(code::invalid_root, path, "expected an SSA ID string or an immediate object");
        check_members(value, path, {"imm", "type"});
        return {integer(value["imm"], path + ".imm"), read_type(value["type"], path + ".type")};
    }

    SsaIncoming incoming(const Json::Value &value, const std::string &path) const
    {
        check_members(value, path, {"block", "value"});
        return {read_string(value["block"], path + ".block"),
                operand(value["value"], path + ".value")};
    }

    SsaInstruction instruction(const Json::Value &value, const std::string &path) const
    {
        check_members(value, path, {"op"}, {"result", "type", "args", "targets", "incoming"});
        SsaInstruction result;
        result.op = read_string(value["op"], path + ".op");
        const auto *shape = operation_shape(result.op);
        if (!shape)
            malformed(code::unknown_op, path + ".op", "unsupported operation " + result.op);
        if (value.isMember("result"))
            result.result = read_string(value["result"], path + ".result");
        if (value.isMember("type"))
            result.type = read_type(value["type"], path + ".type");
        if (value.isMember("args")) {
            result.args = read_array(value["args"], path + ".args",
                                     [this](const auto &item, const auto &item_path) {
                                         return operand(item, item_path);
                                     },
                                     limit::arity);
        }
        if (result.args.size() < shape->min_args || result.args.size() > shape->max_args)
            malformed(code::malformed_arity, path + ".args",
                      "invalid argument count for " + result.op);
        if (value.isMember("targets")) {
            result.targets = read_array(value["targets"], path + ".targets", read_string,
                                        limit::arity);
        }
        if (result.targets.size() != shape->targets)
            malformed(code::malformed_arity, path + ".targets",
                      "invalid target count for " + result.op);
        if (value.isMember("incoming")) {
            result.incoming = read_array(value["incoming"], path + ".incoming",
                                         [this](const auto &item, const auto &item_path) {
                                             return incoming(item, item_path);
                                         },
                                         limit::blocks);
        }
        return result;
    }

    static SsaParameter parameter(const Json::Value &value, const std::string &path)
    {
        check_members(value, path, {"id", "type"});
        return {read_string(value["id"], path + ".id"), read_type(value["type"], path + ".type")};
    }

    SsaBlock block(const Json::Value &value, const std::string &path) const
    {
        check_members(value, path, {"id", "instructions"});
        return {
            read_string(value["id"], path + ".id"),
            read_array(value["instructions"], path + ".instructions",
                       [this](const auto &item, const auto &item_path) {
                           return instruction(item, item_path);
                       },
                       limit::nodes),
        };
    }

    std::string_view source_;
};

Json::Value encode_operand(const SsaOperand &operand) {
    if (const auto *name = std::get_if<std::string>(&operand.value))
        return *name;
    Json::Value output(Json::objectValue);
    output["imm"] = Json::Int64(std::get<std::int64_t>(operand.value));
    output["type"] = operand.type;
    return output;
}

Json::Value encode_instruction(const SsaInstruction &inst) {
    Json::Value output(Json::objectValue);
    output["op"] = inst.op;
    if (inst.result)
        output["result"] = *inst.result;
    if (inst.type)
        output["type"] = *inst.type;
    if (!inst.args.empty()) {
        output["args"] = Json::Value(Json::arrayValue);
        for (const auto &arg : inst.args)
            output["args"].append(encode_operand(arg));
    }
    if (!inst.targets.empty()) {
        output["targets"] = Json::Value(Json::arrayValue);
        for (const auto &target : inst.targets)
            output["targets"].append(target);
    }
    if (!inst.incoming.empty()) {
        output["incoming"] = Json::Value(Json::arrayValue);
        for (const auto &input : inst.incoming) {
            Json::Value incoming(Json::objectValue);
            incoming["block"] = input.block;
            incoming["value"] = encode_operand(input.value);
            output["incoming"].append(std::move(incoming));
        }
    }
    return output;
}

} // namespace

SsaProgram parse_ssa_program(std::string_view json)
{
    // Byte bound, raw NUL, container depth, duplicate keys and trailing input
    // are all established before this function recurses into the document.
    const auto root = detail::json_document(json, "SSA program");
    return ProgramReader(json).program(root);
}

Json::Value detail::encode_ssa_program(const SsaProgram &program) {
    Json::Value output(Json::objectValue);
    output["protocol"] = "dynamo.ssa-program.v1";
    output["ir"] = program.ir;
    output["entry"] = program.entry;
    output["parameters"] = Json::Value(Json::arrayValue);
    for (const auto &param : program.parameters) {
        Json::Value parameter(Json::objectValue);
        parameter["id"] = param.id;
        parameter["type"] = param.type;
        output["parameters"].append(std::move(parameter));
    }
    output["blocks"] = Json::Value(Json::arrayValue);
    for (const auto &block : program.blocks) {
        Json::Value entry(Json::objectValue);
        entry["id"] = block.id;
        entry["instructions"] = Json::Value(Json::arrayValue);
        for (const auto &inst : block.instructions)
            entry["instructions"].append(encode_instruction(inst));
        output["blocks"].append(std::move(entry));
    }
    return output;
}

} // namespace dynamo
