#include "manifest.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace quoinstone::packages {
namespace {
constexpr size_t max_bytes = 65536;
constexpr size_t max_packages = 256;
constexpr size_t max_dependencies = 64;
constexpr size_t max_roots = 256;
constexpr size_t max_approved = 256;

bool valid_part(const std::string& value) {
    if (value.empty() || value.size() > 64) return false;
    return std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    });
}

void validate_id(const Id& id) {
    if (!valid_part(id.name) || !valid_part(id.version))
        throw std::runtime_error("invalid package identity");
}

std::string label(const Id& id) { return id.name + "@" + id.version; }

Id parse_id(const std::string& value) {
    auto at = value.find('@');
    if (at == std::string::npos || value.find('@', at + 1) != std::string::npos)
        throw std::runtime_error("expected name@version");
    Id id{value.substr(0, at), value.substr(at + 1)};
    validate_id(id);
    return id;
}

void validate_manifest(const Manifest& manifest) {
    validate_id(manifest.id);
    if (manifest.dependencies.size() > max_dependencies)
        throw std::runtime_error("too many package dependencies");
    std::set<Id> unique;
    for (const auto& dep : manifest.dependencies) {
        validate_id(dep);
        if (!unique.insert(dep).second)
            throw std::runtime_error("duplicate dependency " + label(dep));
    }
}
} // namespace

Manifest parse_manifest(std::string_view text) {
    if (text.size() > max_bytes) throw std::runtime_error("manifest too large");
    std::istringstream input{std::string(text)};
    std::string line;
    Manifest result;
    bool found_package = false;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        auto space = line.find(' ');
        if (space == std::string::npos) throw std::runtime_error("invalid manifest line");
        auto key = line.substr(0, space);
        auto value = line.substr(space + 1);
        if (key == "package") {
            if (found_package) throw std::runtime_error("duplicate package declaration");
            result.id = parse_id(value);
            found_package = true;
        } else if (key == "requires") {
            if (result.dependencies.size() == max_dependencies)
                throw std::runtime_error("too many package dependencies");
            result.dependencies.push_back(parse_id(value));
        } else {
            throw std::runtime_error("unknown manifest field");
        }
    }
    if (!found_package) throw std::runtime_error("missing package declaration");
    validate_manifest(result);
    return result;
}

Manifest read_manifest(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open manifest");
    std::string text(max_bytes + 1, '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    auto count = file.gcount();
    if (file.bad() || (file.fail() && !file.eof()))
        throw std::runtime_error("cannot read manifest");
    if (static_cast<size_t>(count) > max_bytes)
        throw std::runtime_error("manifest too large");
    text.resize(static_cast<size_t>(count));
    return parse_manifest(text);
}

std::vector<Id> resolve(const std::vector<Manifest>& catalog,
                        const std::vector<Id>& roots,
                        const std::set<Id>& approved) {
    if (catalog.size() > max_packages || roots.size() > max_roots ||
        approved.size() > max_approved)
        throw std::runtime_error("package input limit exceeded");
    std::map<Id, const Manifest*> index;
    for (const auto& manifest : catalog) {
        validate_manifest(manifest);
        if (!index.emplace(manifest.id, &manifest).second)
            throw std::runtime_error("duplicate manifest " + label(manifest.id));
    }
    for (const auto& id : approved) validate_id(id);
    std::map<std::string, std::string> versions;
    std::map<Id, int> state;
    std::vector<Id> result;
    auto visit = [&](auto&& self, const Id& id) -> void {
        validate_id(id);
        if (!approved.contains(id)) throw std::runtime_error("unapproved package " + label(id));
        auto it = index.find(id);
        if (it == index.end()) throw std::runtime_error("missing package " + label(id));
        auto [version, inserted] = versions.emplace(id.name, id.version);
        if (!inserted && version->second != id.version)
            throw std::runtime_error("conflicting versions for " + id.name);
        auto& mark = state[id];
        if (mark == 1) throw std::runtime_error("dependency cycle at " + label(id));
        if (mark == 2) return;
        mark = 1;
        auto dependencies = it->second->dependencies;
        std::sort(dependencies.begin(), dependencies.end());
        for (const auto& dependency : dependencies) self(self, dependency);
        mark = 2;
        result.push_back(id);
    };
    auto ordered = roots;
    std::sort(ordered.begin(), ordered.end());
    for (const auto& root : ordered) visit(visit, root);
    return result;
}
} // namespace quoinstone::packages
