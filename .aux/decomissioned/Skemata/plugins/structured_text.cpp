#include "skemata/plugin.h"
#include "standard_codecs.h"

#include <string>
#include <string_view>

#ifdef SKEMATA_STRUCTURED_JSON
#include <yyjson.h>
#endif

#ifdef SKEMATA_STRUCTURED_YAML
#include <yaml.h>
#endif

#ifdef SKEMATA_STRUCTURED_TOML
#include <toml++/toml.hpp>
#endif

namespace {

skemata_status reject(skemata_writer diagnostic, std::string_view message,
                      skemata_status status = SKEMATA_ERROR) {
    if (diagnostic.write) {
        const auto written = diagnostic.write(diagnostic.context, {message.data(), message.size()});
        if (written != SKEMATA_OK) return written;
    }
    return status;
}

#ifdef SKEMATA_STRUCTURED_JSON
std::string validate_json(std::string_view input) {
    yyjson_read_err error{};
    // Keep numbers as lexical values: valid JSON can exceed machine numeric ranges.
    // No relaxed flags: yyjson requires the entire input and checks string escapes.
    auto* document = yyjson_read_opts(const_cast<char*>(input.data()), input.size(),
                                      YYJSON_READ_NUMBER_AS_RAW, nullptr, &error);
    if (!document) {
        return "JSON error at byte " + std::to_string(error.pos) + ": " +
               (error.msg ? error.msg : "parse failed");
    }
    yyjson_doc_free(document);
    return {};
}
#endif

#ifdef SKEMATA_STRUCTURED_YAML
struct YamlParser {
    yaml_parser_t parser{};
    bool initialized = yaml_parser_initialize(&parser) != 0;

    ~YamlParser() {
        if (initialized) yaml_parser_delete(&parser);
    }
};

std::string yaml_error(const yaml_parser_t& parser) {
    return "YAML error at line " + std::to_string(parser.problem_mark.line + 1) +
           ", column " + std::to_string(parser.problem_mark.column + 1) + ": " +
           (parser.problem ? parser.problem : "parse failed");
}

std::string validate_yaml(std::string_view input) {
    YamlParser state;
    if (!state.initialized) return "could not initialize LibYAML parser";
    auto& parser = state.parser;
    // Let LibYAML consume an optional BOM. The caller has already checked UTF-8.
    yaml_parser_set_input_string(&parser,
                                 reinterpret_cast<const unsigned char*>(input.data()),
                                 input.size());

    // Compose the document to validate alias references without expanding aliases.
    yaml_document_t document{};
    if (!yaml_parser_load(&parser, &document)) return yaml_error(parser);
    const bool has_document = yaml_document_get_root_node(&document) != nullptr;
    yaml_document_delete(&document);
    if (!has_document) return "YAML input must contain exactly one document";

    // Load once more to detect a second document or malformed trailing input.
    if (!yaml_parser_load(&parser, &document)) return yaml_error(parser);
    const bool has_another = yaml_document_get_root_node(&document) != nullptr;
    yaml_document_delete(&document);
    if (has_another) return "YAML input must contain exactly one document";
    return {};
}
#endif

#ifdef SKEMATA_STRUCTURED_TOML
std::string validate_toml(std::string_view input) {
#if TOML_EXCEPTIONS
    try {
        (void)toml::parse(input);
    } catch (const toml::parse_error& error) {
#else
    const auto result = toml::parse(input);
    if (!result) {
        const auto& error = result.error();
#endif
        const auto& location = error.source().begin;
        return "TOML error at line " + std::to_string(location.line) +
               ", column " + std::to_string(location.column) + ": " +
               std::string(error.description());
    }
    return {};
}
#endif

struct Operation {
    std::string_view name;
    skemata_action action;
    std::string (*validate)(std::string_view);
};

#define SKEMATA_STRUCTURED_OPERATIONS(format)                                           \
    {"structured_" #format "_serialize", SKEMATA_SERIALIZE, validate_##format},         \
    {"structured_" #format "_deserialize", SKEMATA_DESERIALIZE, validate_##format},     \
    {"structured_" #format "_validate", SKEMATA_VALIDATE, validate_##format}

// The C ABI takes a mutable user_data pointer; operations only read this table.
Operation operations[] = {
#ifdef SKEMATA_STRUCTURED_JSON
    SKEMATA_STRUCTURED_OPERATIONS(json),
#endif
#ifdef SKEMATA_STRUCTURED_YAML
    SKEMATA_STRUCTURED_OPERATIONS(yaml),
#endif
#ifdef SKEMATA_STRUCTURED_TOML
    SKEMATA_STRUCTURED_OPERATIONS(toml),
#endif
};

#undef SKEMATA_STRUCTURED_OPERATIONS

skemata_status run(void* user_data, const skemata_request* request,
                   skemata_writer output, skemata_writer diagnostic) {
    try {
        const auto& operation = *static_cast<const Operation*>(user_data);
        if (!request || request->action != operation.action)
            return reject(diagnostic, "operation does not support requested action",
                          SKEMATA_UNSUPPORTED);
        const auto input = request->input;
        if (!input.data && input.size)
            return reject(diagnostic, "null input buffer with nonzero size");

        const std::string_view text(input.data ? input.data : "", input.size);
        if (!skemata_utf8_text_validate(reinterpret_cast<const unsigned char*>(text.data()),
                                        text.size()))
            return reject(diagnostic, "input is not well-formed UTF-8");
        if (text.find('\0') != std::string_view::npos)
            return reject(diagnostic, "document contains a literal NUL byte");

        const auto error = operation.validate(text);
        if (!error.empty()) return reject(diagnostic, error);
        if (operation.action == SKEMATA_VALIDATE || text.empty()) return SKEMATA_OK;
        return output.write ? output.write(output.context, input) : SKEMATA_ERROR;
    } catch (...) {
        return SKEMATA_ERROR;
    }
}

} // namespace

SKEMATA_PLUGIN_EXPORT skemata_status skemata_plugin_init_v1(const skemata_plugin_host* host) {
    try {
        if (!host) return SKEMATA_ERROR;
        if (host->abi_version != SKEMATA_PLUGIN_ABI_VERSION || !host->register_operation)
            return reject(host->diagnostic, "incompatible Skemata plugin host", SKEMATA_UNSUPPORTED);
        for (auto& operation : operations) {
            const auto name = operation.name;
            const auto status = host->register_operation(host->context, {name.data(), name.size()},
                                                         run, &operation);
            if (status != SKEMATA_OK) return status;
        }
        return SKEMATA_OK;
    } catch (...) {
        return SKEMATA_ERROR;
    }
}
