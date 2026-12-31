#include <skemata/skemata.hpp>

namespace skemata {

std::vector<std::filesystem::path> path_list(std::string_view paths) {
    std::vector<std::filesystem::path> result;
    while (!paths.empty()) {
        const auto separator = paths.find(':');
        const auto directory = paths.substr(0, separator);
        if (!directory.empty())
            result.emplace_back(directory);
        if (separator == std::string_view::npos)
            break;
        paths.remove_prefix(separator + 1);
    }
    return result;
}

std::optional<std::filesystem::path> find_spec(
    std::string_view name, const std::vector<std::filesystem::path>& directories) {
    if (name.empty())
        return std::nullopt;

    std::filesystem::path candidate(name);
    std::error_code error;
    if (std::filesystem::is_regular_file(candidate, error))
        return candidate;
    if (candidate.has_parent_path() || candidate.has_root_path()
        || candidate == "." || candidate == "..")
        return std::nullopt;

    if (candidate.extension() != ".skml")
        candidate += ".skml";
    for (const auto& directory : directories) {
        const auto file = directory / candidate;
        if (std::filesystem::is_regular_file(file, error))
            return file;
    }
    return std::nullopt;
}

} // namespace skemata
