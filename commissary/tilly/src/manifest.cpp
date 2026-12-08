#include "manifest.hpp"
#include "manifest_data.hpp"
#include "meta_syntax.hpp"
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <yaml.h>
#define VALIJSON_USE_EXCEPTIONS 1
#include <valijson/adapters/nlohmann_json_adapter.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>
#include <regex>
#include <set>
#include <sstream>

extern const char manifest_schema[];
using Json=nlohmann::json;

namespace {

std::string scalar_text(const yaml_node_t& node) {
    return {reinterpret_cast<const char*>(node.data.scalar.value), node.data.scalar.length};
}

// A second pass over the event stream catches constructs that the document
// model cannot represent faithfully: explicit tags (including !!str),
// anchors, aliases, directives and extra documents. Rejecting them here keeps
// the YAML-to-JSON conversion deterministic.
void reject_yaml_constructs(const std::string& yaml) {
    yaml_parser_t parser;
    if (!yaml_parser_initialize(&parser)) throw std::bad_alloc();
    const std::unique_ptr<yaml_parser_t, decltype(&yaml_parser_delete)> owner(&parser, yaml_parser_delete);
    yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char*>(yaml.data()), yaml.size());
    int documents = 0;
    for (;;) {
        yaml_event_t event;
        if (!yaml_parser_parse(&parser, &event))
            throw std::runtime_error("manifest YAML line " + std::to_string(parser.problem_mark.line + 1) +
                                     ": " + (parser.problem ? parser.problem : "parse failed"));
        const std::unique_ptr<yaml_event_t, decltype(&yaml_event_delete)> event_owner(&event, yaml_event_delete);
        if (event.type == YAML_STREAM_END_EVENT) break;
        switch (event.type) {
        case YAML_DOCUMENT_START_EVENT:
            if (++documents > 1)
                throw std::runtime_error("manifest YAML must contain a single document");
            if (event.data.document_start.version_directive ||
                event.data.document_start.tag_directives.start != event.data.document_start.tag_directives.end)
                throw std::runtime_error("manifest YAML directives are unsupported");
            break;
        case YAML_ALIAS_EVENT:
            throw std::runtime_error("manifest YAML aliases are unsupported");
        case YAML_SCALAR_EVENT:
            if (event.data.scalar.tag)
                throw std::runtime_error("manifest YAML explicit tags are unsupported");
            if (event.data.scalar.anchor)
                throw std::runtime_error("manifest YAML anchors are unsupported");
            break;
        case YAML_SEQUENCE_START_EVENT:
            if (event.data.sequence_start.tag)
                throw std::runtime_error("manifest YAML explicit tags are unsupported");
            if (event.data.sequence_start.anchor)
                throw std::runtime_error("manifest YAML anchors are unsupported");
            break;
        case YAML_MAPPING_START_EVENT:
            if (event.data.mapping_start.tag)
                throw std::runtime_error("manifest YAML explicit tags are unsupported");
            if (event.data.mapping_start.anchor)
                throw std::runtime_error("manifest YAML anchors are unsupported");
            break;
        default: break;
        }
    }
}

Json plain_scalar(const std::string& text) {
    if (text.empty() || text == "~" || text == "null" || text == "Null" || text == "NULL") return nullptr;
    if (text == "true" || text == "True" || text == "TRUE") return true;
    if (text == "false" || text == "False" || text == "FALSE") return false;
    std::string_view number(text);
    if (number.starts_with('+')) {
        number.remove_prefix(1);
        if (number.starts_with('-')) return text;
    }
    auto digits = number;
    if (digits.starts_with('-')) digits.remove_prefix(1);
    if (digits.starts_with("0x") || digits.starts_with("0X") ||
        digits.starts_with("0o") || digits.starts_with("0O") ||
        digits.starts_with("0b") || digits.starts_with("0B") ||
        digits == ".inf" || digits == ".Inf" || digits == ".INF" ||
        digits == ".nan" || digits == ".NaN" || digits == ".NAN")
        throw std::runtime_error("manifest YAML requires finite decimal numbers");
    if (digits.empty() || (digits.front() != '.' &&
        (digits.front() < '0' || digits.front() > '9'))) return text;
    double value;
    const auto end = number.data() + number.size();
    const auto parsed = std::from_chars(number.data(), end, value);
    if (parsed.ptr != end || parsed.ec == std::errc::invalid_argument) return text;
    if (parsed.ec != std::errc{} || !std::isfinite(value))
        throw std::runtime_error("manifest YAML numeric value is out of range");
    if (number.find_first_of(".eE") == number.npos) {
        if (std::abs(value) > 9007199254740991.0)
            throw std::runtime_error("manifest YAML integer exceeds exact JSON numeric range");
        return static_cast<int64_t>(value);
    }
    return value;
}

Json yaml_value(yaml_document_t& document, int id, std::set<int>& seen, unsigned depth) {
    if (depth > 128) throw std::runtime_error("manifest YAML nesting limit exceeded");
    if (!seen.insert(id).second) throw std::runtime_error("manifest YAML aliases are unsupported");
    const auto& node = *yaml_document_get_node(&document, id);
    if (node.type == YAML_SEQUENCE_NODE) {
        Json result = Json::array();
        for (auto item = node.data.sequence.items.start; item != node.data.sequence.items.top; ++item)
            result.push_back(yaml_value(document, *item, seen, depth + 1));
        return result;
    }
    if (node.type == YAML_MAPPING_NODE) {
        Json result = Json::object();
        for (auto pair = node.data.mapping.pairs.start; pair != node.data.mapping.pairs.top; ++pair) {
            const auto& key = *yaml_document_get_node(&document, pair->key);
            if (key.type != YAML_SCALAR_NODE || !seen.insert(pair->key).second)
                throw std::runtime_error("manifest YAML requires scalar keys without aliases");
            auto name = scalar_text(key);
            if (name == "<<")
                throw std::runtime_error("manifest YAML merge keys are unsupported: " + name);
            if (result.contains(name))
                throw std::runtime_error("manifest YAML duplicate key: " + name);
            result[name] = yaml_value(document, pair->value, seen, depth + 1);
        }
        return result;
    }

    auto text = scalar_text(node);
    return node.data.scalar.style == YAML_PLAIN_SCALAR_STYLE ? plain_scalar(text) : Json(std::move(text));
}

Json parse_yaml(const std::string& yaml) {
    reject_yaml_constructs(yaml);
    yaml_parser_t parser;
    if (!yaml_parser_initialize(&parser)) throw std::bad_alloc();
    const std::unique_ptr<yaml_parser_t, decltype(&yaml_parser_delete)> owner(&parser, yaml_parser_delete);
    yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char*>(yaml.data()), yaml.size());
    const auto load = [&](yaml_document_t& document) {
        if (!yaml_parser_load(&parser, &document))
            throw std::runtime_error("manifest YAML line " + std::to_string(parser.problem_mark.line + 1) +
                                     ": " + (parser.problem ? parser.problem : "parse failed"));
        return std::unique_ptr<yaml_document_t, decltype(&yaml_document_delete)>(&document, yaml_document_delete);
    };
    yaml_document_t document;
    const auto first = load(document);
    std::set<int> seen;
    auto result = yaml_document_get_root_node(&document) ? yaml_value(document, 1, seen, 0) : Json();
    if (!parser.stream_end_produced) {
        yaml_document_t extra;
        const auto next = load(extra);
        if (yaml_document_get_root_node(&extra))
            throw std::runtime_error("manifest YAML must contain a single document");
    }
    return result;
}

std::string quote_key(const std::string& key) {
    return Json(key).dump(-1, ' ', false, Json::error_handler_t::replace);
}

bool valid_utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c < 0x80) { ++i; continue; }
        std::size_t length;
        std::uint32_t code;
        if ((c & 0xE0) == 0xC0) { length = 2; code = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { length = 3; code = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { length = 4; code = c & 0x07; }
        else return false;
        if (i + length > text.size()) return false;
        for (std::size_t j = 1; j < length; ++j) {
            const auto cc = static_cast<unsigned char>(text[i + j]);
            if ((cc & 0xC0) != 0x80) return false;
            code = (code << 6) | (cc & 0x3F);
        }
        if (code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) return false;
        if ((length == 2 && code < 0x80) || (length == 3 && code < 0x800) ||
            (length == 4 && code < 0x10000)) return false;
        i += length;
    }
    return true;
}

bool forbidden_control(std::string_view text) {
    for (const auto c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20 && byte != '\t' && byte != '\n' && byte != '\r') return true;
        if (byte == 0x7f) return true;
    }
    return false;
}

void validate_text_impl(const Json& value, std::string_view context, const std::string& path) {
    if (value.is_string()) {
        const auto& text = value.get_ref<const std::string&>();
        if (!valid_utf8(text))
            throw std::runtime_error(std::string(context) + ": invalid UTF-8 at " + path);
        if (forbidden_control(text))
            throw std::runtime_error(std::string(context) + ": control character at " + path);
    } else if (value.is_object()) {
        for (const auto& [key, child] : value.items()) {
            if (!valid_utf8(key) || forbidden_control(key))
                throw std::runtime_error(std::string(context) + ": invalid key text at " + path + "." + quote_key(key));
            validate_text_impl(child, context, path + "." + quote_key(key));
        }
    } else if (value.is_array()) {
        for (std::size_t i = 0; i < value.size(); ++i)
            validate_text_impl(value[i], context, path + "[" + std::to_string(i) + "]");
    }
}

} // namespace

std::string extract_manifest(std::string& source) {
    static const std::regex prefix(R"(^([[:space:]]|--[^\n]*\n|#[^\n]*\n)*G:Declare\s*\(\s*Program\b[^)]*\)\s*\{)");
    size_t position = 0;
    for (;;) {
        while (position < source.size() && std::isspace(static_cast<unsigned char>(source[position])))
            ++position;
        if (source.compare(position, 2, "--") == 0 || source.compare(position, 1, "#") == 0) {
            const auto nl = source.find('\n', position);
            if (nl == source.npos) return {};
            position = nl + 1;
        } else if (source.compare(position, 2, "%{") == 0) {
            position = tilly_meta::directive_end(source, position);
            if (position == source.npos) throw std::runtime_error("unterminated meta directive");
            while (position < source.size() && std::isspace(static_cast<unsigned char>(source[position])))
                ++position;
            if (position < source.size() && source[position] == ';') ++position;
        } else break;
    }
    std::smatch m;
    if (!std::regex_search(source.cbegin() + position, source.cend(), m, prefix)) return {};
    size_t start=position+m.length();
    unsigned depth=1;
    char quote=0;
    for (size_t i=start;i<source.size();++i) {
        char c=source[i];
        if (quote) {
            if (c=='\\' && quote=='"') ++i;
            else if (c==quote) quote=0;
        } else if (c=='#' && (i==start || isspace(static_cast<unsigned char>(source[i-1])))) {
            i=source.find('\n',i);
            if (i==source.npos) break;
        } else if ((c=='"' || c=='\'') && (i==start || !isalnum(static_cast<unsigned char>(source[i-1])))) quote=c;
        else if (c=='{') ++depth;
        else if (c=='}' && --depth==0) {
            auto result=source.substr(start,i-start);
            for (size_t j=start;j<i;++j) if (source[j]!='\n') source[j]=' ';
            return result;
        }
    }
    throw std::runtime_error("unterminated Program manifest");
}

ProgramManifest validate_manifest(const std::string& manifest) {
    // Constructor-valued mapping entries are opaque Tilly descriptors.
    // Quote the whole descriptor before the YAML parser sees its named arguments.
    static const std::regex ext(R"(^([ \t]*(?:-\s+)?[\w$.-]+:\s*)(Extern(?:Prog|Config)\(.*\))([ \t]*(?:#.*)?)$)");
    std::istringstream input(manifest);
    std::string line,yaml;
    while (std::getline(input,line)) {
        std::smatch m;
        if (std::regex_match(line,m,ext)) line=m[1].str()+Json(m[2].str()).dump()+m[3].str();
        yaml+=line+"\n";
    }
    Json data = tilly_manifest_data::yaml(yaml);
    tilly_manifest_data::validate(data, manifest_schema, "Program manifest");
    return {data.dump(2), data.value("daemonizable", false), data.contains("sandbox")};
}

Json tilly_manifest_data::yaml(const std::string &source) {
    return parse_yaml(source);
}

void tilly_manifest_data::validate_text(const Json &data, std::string_view context) {
    validate_text_impl(data, context, "<root>");
}

void tilly_manifest_data::validate(const Json &data, const char *source, std::string_view context) {
    auto definition = Json::parse(source);
    if (context == "Marble manifest") {
        if (!definition.is_object() || !definition.contains("$id") ||
            !definition.at("$id").is_string())
            throw std::runtime_error("Marble manifest schema has no $id");
        const auto required_id = definition.at("$id").get_ref<const std::string&>();
        if (!data.is_object() || !data.contains("$schema"))
            throw std::runtime_error("Marble manifest requires $schema");
        if (data.at("$schema") != required_id)
            throw std::runtime_error("Marble manifest requires $schema " + required_id);
    }
    if (!definition.is_object() || !definition.contains("$schema") ||
        !definition.at("$schema").is_string() ||
        definition.at("$schema").get_ref<const std::string&>() !=
            "http://json-schema.org/draft-07/schema#")
        throw std::runtime_error(std::string(context) + " schema has unsupported $schema");
    tilly_manifest_data::validate_text(data, context);
    valijson::Schema schema;
    using Adapter=valijson::adapters::NlohmannJsonAdapter;
    valijson::SchemaParser().populateSchema(Adapter(definition),schema);
    valijson::ValidationResults errors;
    if (!valijson::Validator().validate(schema,Adapter(data),&errors)) {
        valijson::ValidationResults::Error e;
        std::string message(context);
        while(errors.popError(e)) {
            message+="\n";
            for(const auto& part:e.context) message+=part;
            message+=" "+e.description;
        }
        throw std::runtime_error(message);
    }
}
