#include "tex.hpp"

#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
namespace tex = quoinstone::tex;

namespace {

void require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void write(const fs::path& path, const char* text)
{
    std::ofstream file(path);
    file << text;
    file.close();
    require(file.good(), "could not write " + path.string());
}

std::string read(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    require(file.good(), "could not read " + path.string());
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void require_success(const tex::Result& result)
{
    require(static_cast<bool>(result), result.error + "\n" + result.diagnostics);
    require(result.exit_code == 0 && result.signal == 0, "unexpected child status");
    require(!result.diagnostics.empty(), "missing diagnostics");
    require(read(result.output).rfind("%!PS-Adobe", 0) == 0, "missing PostScript header");
}

void smoke(const fs::path& launchers, const fs::path& root)
{
    const tex::Compiler compiler(launchers);
    const auto caller_directory = fs::current_path();
    const auto source = root / "source with spaces";
    fs::create_directories(source / "parts");
    write(source / "parts/line.tex", "A shared line of text.\n");

    tex::Request plain{tex::Workflow::plain, source / "-plain with spaces.tex",
                       root / "plain.ps", {"parts/line.tex"}};
    write(plain.input, "\\input parts/line.tex\n\\bye\n");
    tex::Request latex{tex::Workflow::latex, source / "latex with spaces.tex",
                       {}, {"parts/line.tex"}};
    write(latex.input, "\\documentclass{article}\n\\begin{document}\n"
                       "\\input{parts/line.tex}\n\\end{document}\n");

    // Both calls use the same staged job name, but separate workspaces.
    auto plain_job = std::async(std::launch::async, [&] { return compiler.compile(plain); });
    const auto latex_result = compiler.compile(latex);
    const auto plain_result = plain_job.get();
    require_success(plain_result);
    require_success(latex_result);
    require(plain_result.output == plain.output, "unexpected explicit output path");
    require(latex_result.output == source / "latex with spaces.ps", "wrong default output");
    require(fs::current_path() == caller_directory, "caller directory changed");

    // A successful engine exit without pages must preserve a preceding result.
    const auto previous_plain = read(plain_result.output);
    write(plain.input, "\\bye\n");
    const auto no_pages = compiler.compile(plain);
    require(!no_pages && no_pages.exit_code == 0 && no_pages.output.empty(),
            "zero pages reported as success");
    require(read(plain_result.output) == previous_plain, "zero-page job changed output");

    // A failing launcher reports its status and both output streams.
    const auto previous_latex = read(latex_result.output);
    write(latex.input, "\\documentclass{article}\n\\begin{document}\n"
                       "\\UndefinedExampleCommand\n\\end{document}\n");
    const auto bad_latex = compiler.compile(latex);
    require(!bad_latex && bad_latex.exit_code > 0 && bad_latex.output.empty(),
            "bad LaTeX reported as success");
    require(bad_latex.diagnostics.find("Undefined control sequence") != std::string::npos &&
                bad_latex.diagnostics.find("LaTeX compilation failed") != std::string::npos,
            "missing launcher diagnostics:\n" + bad_latex.diagnostics);
    require(read(latex_result.output) == previous_latex, "failed LaTeX changed output");

    const tex::Compiler missing(root / "missing launchers");
    const auto no_launcher = missing.compile(plain);
    require(!no_launcher && no_launcher.exit_code == -1 && no_launcher.output.empty(),
            "missing launcher reported as success");
    plain.output = plain.input;
    require(!compiler.compile(plain), "allowed replacing the input");

    for (const auto& directory : {root, source}) {
        for (const auto& entry : fs::directory_iterator(directory)) {
            const auto name = entry.path().filename().string();
            require(name.rfind(".tex-sdk.", 0) != 0 && name != "plain.fmt" &&
                        entry.path().extension() != ".log",
                    "unexpected artifact: " + entry.path().string());
        }
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::cerr << "usage: smoke LAUNCHER_DIRECTORY EMPTY_TEMP_DIRECTORY\n";
        return 2;
    }
    try {
        smoke(argv[1], fs::absolute(argv[2]));
        std::cout << "SDK smoke test passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
