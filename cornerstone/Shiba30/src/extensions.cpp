#include "extensions.hpp"
#include "shiba30_lua.h"
#include "shiba30_plugin.h"
#include <algorithm>
#include <initializer_list>
#include <map>
#include <new>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <yaml.h>

namespace shiba_app {
namespace fs = std::filesystem;
using std::string;
using std::string_view;

namespace {
[[noreturn]] void error(yaml_mark_t mark, const string &message) {
    throw std::runtime_error(std::to_string(mark.line + 1) + ":" + std::to_string(mark.column + 1) +
                             ": " + message);
}

class Parser {
    yaml_parser_t parser;

  public:
    explicit Parser(const string &input) {
        if (!yaml_parser_initialize(&parser)) throw std::bad_alloc();
        yaml_parser_set_input_string(&parser, reinterpret_cast<const unsigned char *>(input.data()),
                                     input.size());
    }
    ~Parser() { yaml_parser_delete(&parser); }

    void load(yaml_document_t &document) {
        if (!yaml_parser_load(&parser, &document))
            error(parser.problem_mark, parser.problem ? parser.problem : "invalid YAML");
    }
};

struct Document {
    yaml_document_t data;
    explicit Document(Parser &parser) { parser.load(data); }
    ~Document() { yaml_document_delete(&data); }
};

using Fields = std::map<string, yaml_node_t *>;

string scalar(yaml_node_t &node, string_view label) {
    if (node.type != YAML_SCALAR_NODE || !node.data.scalar.length)
        error(node.start_mark, "expected a nonempty scalar for " + string(label));
    string value(reinterpret_cast<const char *>(node.data.scalar.value), node.data.scalar.length);
    if (value.find('\0') != string::npos) error(node.start_mark, "NUL byte in " + string(label));
    return value;
}

class Manifest {
    yaml_document_t &doc;
    fs::path directory;

    Fields fields(yaml_node_t &node, std::initializer_list<string_view> allowed = {}) const {
        if (node.type != YAML_MAPPING_NODE) error(node.start_mark, "expected a mapping");
        Fields result;
        const auto &pairs = node.data.mapping.pairs;
        for (auto pair = pairs.start; pair != pairs.top; ++pair) {
            auto &keyNode = *yaml_document_get_node(&doc, pair->key);
            auto key = scalar(keyNode, "mapping key");
            if (allowed.size() && std::find(allowed.begin(), allowed.end(), key) == allowed.end())
                error(keyNode.start_mark, "unknown field: " + key);
            if (!result.emplace(key, yaml_document_get_node(&doc, pair->value)).second)
                error(keyNode.start_mark, "duplicate field: " + key);
        }
        return result;
    }

    string path(yaml_node_t &node) const { return (directory / scalar(node, "path")).string(); }

    template <class Register>
    void entries(const Fields &root, const char *key, std::initializer_list<string_view> allowed,
                 Register add) const {
        auto found = root.find(key);
        if (found == root.end()) return;
        auto &sequence = *found->second;
        if (sequence.type != YAML_SEQUENCE_NODE)
            error(sequence.start_mark, string("expected a sequence for ") + key);
        const auto &items = sequence.data.sequence.items;
        for (auto item = items.start; item != items.top; ++item) {
            auto &entry = *yaml_document_get_node(&doc, *item);
            auto values = fields(entry, allowed);
            auto required = [&](const char *name) {
                auto field = values.find(name);
                if (field == values.end())
                    throw std::runtime_error(string("missing field: ") + name);
                return scalar(*field->second, name);
            };
            const auto file = values.find("file"), source = values.find("source");
            if ((file == values.end()) == (source == values.end()))
                error(entry.start_mark, "expected exactly one of file or source");
            const auto program = file != values.end() ? readFile(path(*file->second))
                                                      : scalar(*source->second, "source");
            if (program.find('\0') != string::npos)
                error(entry.start_mark, "extension source contains a NUL byte");
            try {
                add(required, program);
            } catch (const std::exception &e) {
                error(entry.start_mark, e.what());
            }
        }
    }

  public:
    Manifest(yaml_document_t &doc, fs::path directory)
        : doc(doc), directory(std::move(directory)) {}

    void apply(Extensions &extensions, yaml_node_t &node) const {
        auto root = fields(node, {"hooks", "atx", "lua_stages", "plugins", "pipeline"});
        if (auto item = root.find("plugins"); item != root.end())
            for (const auto &[name, value] : fields(*item->second))
                if (!sh_lua_plugin(extensions.context, name.c_str(), path(*value).c_str()))
                    throw std::runtime_error(sh_error(extensions.context));
        if (auto item = root.find("pipeline"); item != root.end()) {
            const auto program = readFile(path(*item->second));
            if (program.find('\0') != string::npos)
                error(item->second->start_mark, "MuLL pipeline contains a NUL byte");
            extensions.pipeline(program);
        }
        entries(root, "hooks", {"kind", "name", "language", "file", "source"},
                [&](const auto &get, const string &source) {
                    extensions.hook(get("kind"), get("name"), get("language"), source);
                });
        entries(root, "atx", {"slot", "kind", "file", "source"},
                [&](const auto &get, const string &source) {
                    extensions.atx(get("slot"), get("kind"), source);
                });
        entries(
            root, "lua_stages", {"phase", "file", "source"},
            [&](const auto &get, const string &source) { extensions.stage(get("phase"), source); });
    }
};
} // namespace

void Extensions::check(int ok) const {
    if (!ok) throw std::runtime_error(sh_error(context));
}

void Extensions::hook(const string &kind, const string &name, const string &language,
                      const string &source) {
    static const std::map<string_view, sh_hook> kinds = {{"directive", SH_DIRECTIVE},
                                                         {"block", SH_BLOCK},
                                                         {"pragma", SH_PRAGMA},
                                                         {"format", SH_FORMAT},
                                                         {"sink", SH_SINK}};
    auto found = kinds.find(kind);
    if (found == kinds.end()) throw std::runtime_error("bad hook: " + kind);
    if (language != "lua" && language != "tcl")
        throw std::runtime_error("bad hook language: " + language);
    check(sh_script_hook(context, found->second, name.c_str(), language.c_str(), source.c_str()));
    if (found->second == SH_SINK) scriptSinks.insert(name);
}

void Extensions::atx(const string &slot, const string &kind, const string &grammar) {
    static const std::map<string_view, sh_slot> slots = {
        {"declaration", SH_DECLARATION}, {"statement", SH_STATEMENT}, {"primary", SH_PRIMARY}};
    auto found = slots.find(slot);
    if (found == slots.end()) throw std::runtime_error("bad slot: " + slot);
    check(sh_atx(context, found->second, kind.c_str(), grammar.c_str()));
}

void Extensions::stage(const string &phase, const string &source) {
    static const std::map<string_view, sh_phase> phases = {
        {"analyze", SH_ANALYZE}, {"transform", SH_TRANSFORM}, {"adapt", SH_ADAPT}, {"desugar", SH_DESUGAR}};
    auto found = phases.find(phase);
    if (found == phases.end()) throw std::runtime_error("bad Lua stage: " + phase);
    check(sh_lua_stage(context, found->second, source.c_str()));
}

void Extensions::pipeline(const string &source) {
    check(sh_set_pipeline(context, source.c_str()));
}

void Extensions::loadManifest(const fs::path &file) {
    try {
        const auto input = readFile(file);
        Parser parser(input);
        Document doc(parser);
        auto root = yaml_document_get_root_node(&doc.data);
        if (!root) return;
        Document trailing(parser);
        if (auto extra = yaml_document_get_root_node(&trailing.data))
            error(extra->start_mark, "expected a single YAML document");
        Manifest(doc.data, fs::absolute(file).parent_path()).apply(*this, *root);
    } catch (const std::exception &e) {
        throw std::runtime_error(file.string() + ": " + e.what());
    }
}
} // namespace shiba_app
