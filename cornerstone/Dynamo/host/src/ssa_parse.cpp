#include <dynamo/ssa.hpp>
#include <json/json.h>

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <stdexcept>
#include <type_traits>

namespace dynamo {
namespace {

[[noreturn]] void malformed(const std::string &path, const std::string &message)
{
    throw std::invalid_argument(path + ": " + message);
}

void check_members(const Json::Value &value, const std::string &path,
                   std::initializer_list<std::string_view> required,
                   std::initializer_list<std::string_view> optional = {})
{
    if (!value.isObject())
        malformed(path, "expected an object");
    for (const auto &key : value.getMemberNames()) {
        if (std::ranges::find(required, key) == required.end() &&
            std::ranges::find(optional, key) == optional.end()) {
            Json::StreamWriterBuilder writer;
            writer["indentation"] = "";
            malformed(path, "unexpected member " + Json::writeString(writer, Json::Value(key)));
        }
    }
    for (auto name : required) {
        if (!value.isMember(name.data(), name.data() + name.size()))
            malformed(path + "." + std::string(name), "missing required member");
    }
}

std::string read_string(const Json::Value &value, const std::string &path)
{
    if (!value.isString())
        malformed(path, "expected a string");
    auto text = value.asString();
    if (text.empty() || text.find('\0') != std::string::npos)
        malformed(path, "expected a nonempty string without NUL");
    return text;
}

template <class Parse>
auto read_array(const Json::Value &value, const std::string &path, Parse parse)
{
    if (!value.isArray())
        malformed(path, "expected an array");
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
            malformed("$.protocol", "expected dynamo.ssa-program.v1");
        return {
            read_string(value["ir"], "$.ir"),
            read_string(value["entry"], "$.entry"),
            read_array(value["parameters"], "$.parameters", parameter),
            read_array(value["blocks"], "$.blocks", [this](const auto &item, const auto &path) {
                return block(item, path);
            }),
        };
    }

private:
    std::int64_t integer(const Json::Value &value, const std::string &path) const
    {
        // isInt64() alone also accepts integral doubles. JsonCpp additionally
        // accepts some invalid integer tokens (e.g. 01), so check the spelling.
        if (value.type() != Json::intValue && value.type() != Json::uintValue)
            malformed(path, "expected a signed 64-bit JSON integer");
        const auto start = static_cast<std::size_t>(value.getOffsetStart());
        const auto limit = static_cast<std::size_t>(value.getOffsetLimit());
        const auto token = source_.substr(start, limit - start);
        auto digits = token;
        if (digits.starts_with('-'))
            digits.remove_prefix(1);
        std::int64_t result{};
        const auto end = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), end, result);
        if (parsed.ec != std::errc{} || parsed.ptr != end ||
            (digits.size() > 1 && digits.front() == '0'))
            malformed(path, "expected a signed 64-bit JSON integer");
        return result;
    }

    SsaOperand operand(const Json::Value &value, const std::string &path) const
    {
        if (value.isString())
            return {read_string(value, path), {}};
        if (!value.isObject())
            malformed(path, "expected an SSA ID string or an immediate object");
        check_members(value, path, {"imm", "type"});
        return {integer(value["imm"], path + ".imm"), read_string(value["type"], path + ".type")};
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
        if (value.isMember("result"))
            result.result = read_string(value["result"], path + ".result");
        if (value.isMember("type"))
            result.type = read_string(value["type"], path + ".type");
        if (value.isMember("args")) {
            result.args = read_array(value["args"], path + ".args",
                                     [this](const auto &item, const auto &item_path) {
                                         return operand(item, item_path);
                                     });
        }
        if (value.isMember("targets"))
            result.targets = read_array(value["targets"], path + ".targets", read_string);
        if (value.isMember("incoming")) {
            result.incoming = read_array(value["incoming"], path + ".incoming",
                                         [this](const auto &item, const auto &item_path) {
                                             return incoming(item, item_path);
                                         });
        }
        return result;
    }

    static SsaParameter parameter(const Json::Value &value, const std::string &path)
    {
        check_members(value, path, {"id", "type"});
        return {read_string(value["id"], path + ".id"), read_string(value["type"], path + ".type")};
    }

    SsaBlock block(const Json::Value &value, const std::string &path) const
    {
        check_members(value, path, {"id", "instructions"});
        return {
            read_string(value["id"], path + ".id"),
            read_array(value["instructions"], path + ".instructions",
                       [this](const auto &item, const auto &item_path) {
                           return instruction(item, item_path);
                       }),
        };
    }

    std::string_view source_;
};

} // namespace

SsaProgram parse_ssa_program(std::string_view json)
{
    if (json.empty())
        malformed("$", "expected a JSON object");
    // JsonCpp can interpret a raw NUL as end-of-input even when more bytes follow.
    if (json.find('\0') != std::string_view::npos)
        malformed("$", "unexpected raw NUL in JSON input");
    Json::CharReaderBuilder builder;
    Json::CharReaderBuilder::strictMode(&builder.settings_);
    builder["collectComments"] = false;
    builder["skipBom"] = false;
    Json::Value root;
    std::string error;
    try {
        const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(json.data(), json.data() + json.size(), &root, &error))
            malformed("$", "invalid JSON: " + error);
    } catch (const Json::Exception &exception) {
        malformed("$", "invalid JSON: " + std::string(exception.what()));
    }
    return ProgramReader(json).program(root);
}

} // namespace dynamo
