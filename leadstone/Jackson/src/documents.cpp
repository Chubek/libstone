#include "dombuild/documents.h"
#include <nlohmann/json.hpp>
#include <yaml-cpp/yaml.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
using json = nlohmann::json;

static json yaml_json(const YAML::Node &node, unsigned depth = 0) {
    if (depth > 128) throw std::runtime_error("YAML nesting exceeds 128 levels");
    if (node.IsNull()) return nullptr;
    if (node.IsSequence()) {
        json result = json::array();
        for (const auto &value : node) result.push_back(yaml_json(value, depth + 1));
        return result;
    }
    if (node.IsMap()) {
        json result = json::object();
        for (const auto &entry : node) {
            auto key = entry.first.as<std::string>();
            if (result.contains(key)) throw std::runtime_error("duplicate YAML key: " + key);
            result[key] = yaml_json(entry.second, depth + 1);
        }
        return result;
    }
    auto text = node.Scalar();
    if (node.Tag() == "!" || node.Tag() == "tag:yaml.org,2002:str") return text;
    if (text == "true" || text == "True" || text == "TRUE") return true;
    if (text == "false" || text == "False" || text == "FALSE") return false;
    // JSON number syntax avoids converting revisions such as 00123 to numbers.
    auto scalar = json::parse(text, nullptr, false);
    if (!scalar.is_discarded() && scalar.is_number()) return scalar;
    return text;
}
extern "C" int dbld_document_parse(const char *text, const char *format, char **out,
                                    char *error, size_t capacity) {
    *out = nullptr;
    try {
        json result;
        if (!std::strcmp(format, "json")) result = json::parse(text);
        else if (!std::strcmp(format, "yaml") || !std::strcmp(format, "yml")) result = yaml_json(YAML::Load(text));
        else throw std::runtime_error("unsupported document format: " + std::string(format));
        auto data = result.dump();
        *out = static_cast<char *>(std::malloc(data.size() + 1));
        if (!*out) throw std::bad_alloc();
        std::memcpy(*out, data.c_str(), data.size() + 1);
        return 0;
    } catch (const std::exception &e) { std::snprintf(error, capacity, "%s", e.what()); return -1; }
}
extern "C" int dbld_document_load(const char *path, char **out, char *error, size_t capacity) {
    try {
        std::ifstream input(path);
        if (!input) throw std::runtime_error("cannot open document: " + std::string(path));
        std::ostringstream data; data << input.rdbuf();
        auto extension = std::string(path).substr(std::string(path).find_last_of('.') + 1);
        return dbld_document_parse(data.str().c_str(), extension.c_str(), out, error, capacity);
    } catch (const std::exception &e) { *out = nullptr; std::snprintf(error, capacity, "%s", e.what()); return -1; }
}
