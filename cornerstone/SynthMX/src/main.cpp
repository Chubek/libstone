#include "synthesis.hpp"

#include <fstream>

namespace
{
void emit_cli(const smx::Spec& spec)
{
    if (!spec.cli)
    {
        const auto source = spec.source == smx::Source::directory ? "directory" : "stdin_bytes";
        std::cout << "smx::Source::" << source;
        return;
    }

    const auto& cli = *spec.cli;
    std::cout << "smx::Cli{" << smx::cpp_bytes(cli.name) << ", "
              << (cli.stdin_enabled ? "true" : "false") << ", ";
    if (cli.directory)
    {
        const auto& directory = *cli.directory;
        std::cout << "smx::DirectoryArgument{" << smx::cpp_bytes(directory.name) << ", "
                  << (directory.default_path ? smx::cpp_bytes(*directory.default_path)
                                             : "std::nullopt")
                  << '}';
    }
    else
        std::cout << "std::nullopt";

    std::cout << ", {";
    for (std::size_t i = 0; i < cli.all_options.size(); ++i)
    {
        if (i != 0)
            std::cout << ", ";
        std::cout << smx::cpp_bytes(cli.all_options[i]);
    }
    std::cout << "}}";
}

void emit(const smx::Spec& spec, const smx::Term& term)
{
    std::cout << "#include <synthmx/runtime.hpp>\n\n"
              << "int main(int argc, char** argv)\n{\n"
              << "    return smx::cli(";
    emit_cli(spec);
    std::cout << ", argc, argv,\n"
              << "        []([[maybe_unused]] const smx::Input& in) { return "
              << smx::expression(term, true) << "; });\n}\n";
    std::cout.flush();
    if (!std::cout)
        throw std::runtime_error("could not write generated source");
}
}

int main(int argc, char** argv)
{
    const std::string_view command = argc > 1 ? argv[1] : "";
    if ((argc != 3 && command != "run") || argc < 3 ||
        (command != "check" && command != "synth" && command != "emit" && command != "run"))
    {
        std::cerr << "usage: synthmx {check|synth|emit} SPEC\n"
                  << "       synthmx run SPEC [ARG ...]\n";
        return 2;
    }
    try
    {
        std::ifstream file(argv[2], std::ios::binary);
        if (!file)
            throw std::runtime_error("could not open specification");
        const auto spec = smx::parse(file);
        if (command == "check")
        {
            smx::check(spec);
            return 0;
        }
        const auto result = smx::solve(spec);
        using namespace libstone::firestone::synth;
        if (result.status != SearchStatus::Found || !result.candidate)
        {
            std::cerr << status_name(result.status) << ": " << result.diagnostic << '\n';
            return 1;
        }
        const auto& term = *result.candidate;
        if (command == "run")
        {
            const auto run = [&](const smx::Input& in) { return smx::execute(term, in); };
            if (spec.cli)
                return smx::cli(*spec.cli, argc - 2, argv + 2, run);
            return smx::cli(spec.source, argc - 2, argv + 2, run);
        }
        if (command == "emit")
            emit(spec, term);
        else
            std::cout << "found (finite examples), " << result.trace.candidates
                      << " constructions\n" << smx::expression(term, false) << '\n';
        return 0;
    }
    catch (const smx::Diagnostic& error)
    {
        std::cerr << argv[2] << ':' << error.span.line << ':' << error.span.column
                  << ": " << error.what() << '\n';
        return 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << argv[2] << ": " << error.what() << '\n';
        return 1;
    }
}
