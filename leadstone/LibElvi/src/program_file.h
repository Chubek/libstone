#ifndef DOMHTTP_PROGRAM_FILE_H
#define DOMHTTP_PROGRAM_FILE_H

#include <filesystem>
#include <string_view>

namespace domhttp::detail {

inline std::string_view program_file_runtime(const std::filesystem::path& path) {
    const auto extension = path.extension();
    if (extension == ".lua" && path.stem().extension() != ".domhttpctl") return "lua";
#ifdef LIBELVI_HAS_EXTENS1BL
    if (extension == ".ccamr") return "ccamr";
    if (extension == ".lazuli") return "lazuli";
    if (extension == ".xtl") return "xtl";
#endif
    return {};
}

} // namespace domhttp::detail

#endif
