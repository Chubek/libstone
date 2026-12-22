#ifndef QUOINSTONE_TEX_SDK_TEX_HPP
#define QUOINSTONE_TEX_SDK_TEX_HPP

#include <filesystem>
#include <string>
#include <vector>

namespace quoinstone::tex {

enum class Workflow { plain, latex };

struct Request {
    Workflow workflow = Workflow::plain;
    std::filesystem::path input;
    // An empty path selects INPUT with its extension replaced by .ps.
    std::filesystem::path output;
    // Regular files to stage, named relative to the input's directory.
    std::vector<std::filesystem::path> support_files;
};

struct Result {
    // Set only after the PostScript has been published.
    std::filesystem::path output;
    std::string diagnostics; // Launcher stdout and stderr together.
    int exit_code = -1;      // -1 when no normal launcher exit was observed.
    int signal = 0;          // Nonzero if the launcher terminated by signal.
    std::string error;       // Empty on success.

    explicit operator bool() const noexcept { return !output.empty(); }
};

class Compiler {
public:
    // Directory containing the repository's plain and latex launchers.
    explicit Compiler(const std::filesystem::path& launcher_directory);

    Result compile(const Request& request) const;

private:
    std::filesystem::path launcher_directory_;
};

} // namespace quoinstone::tex

#endif
