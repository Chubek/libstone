#include "manifest.hpp"
#include "meta_syntax.hpp"
#include <cctype>
#include "mulib-yaml.h"
#define VALIJSON_USE_EXCEPTIONS 1
#include <valijson/adapters/nlohmann_json_adapter.hpp>
#include <valijson/schema_parser.hpp>
#include <valijson/validator.hpp>
#include <regex>
#include <sstream>

extern const char manifest_schema[];
using Json=nlohmann::json;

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
    mulib_yaml_error_t error{};
    std::unique_ptr<mulib_json_t,decltype(&mulib_json_destroy)> doc(
        mulib_yaml_parse(yaml.data(),yaml.size(),&error),mulib_json_destroy);
    if (!doc) throw std::runtime_error("manifest YAML line "+std::to_string(error.line)+": "+error.message);
    std::unique_ptr<char,decltype(&free)> bytes(mulib_json_stringify(doc.get(),0),free);
    if (!bytes) throw std::bad_alloc();
    Json data=Json::parse(bytes.get());
    valijson::Schema schema;
    auto definition=Json::parse(manifest_schema);
    using Adapter=valijson::adapters::NlohmannJsonAdapter;
    valijson::SchemaParser().populateSchema(Adapter(definition),schema);
    valijson::ValidationResults errors;
    if (!valijson::Validator().validate(schema,Adapter(data),&errors)) {
        valijson::ValidationResults::Error e;
        std::string message="Program manifest";
        while(errors.popError(e)) {
            message+="\n";
            for(const auto& part:e.context) message+=part;
            message+=" "+e.description;
        }
        throw std::runtime_error(message);
    }
    return {data.dump(2),data.value("daemonizable",false),data.contains("sandbox")};
}
