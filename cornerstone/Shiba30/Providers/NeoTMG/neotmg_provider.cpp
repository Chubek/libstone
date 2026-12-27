#include "../provider_internal.hpp"
namespace shiba30::frontend {
provider_install neotmg_parser(std::string name,std::string executable,std::string grammar_path,
                               std::string plugin_path,provider_limits limits) {
    detail::require(!grammar_path.empty(), "NeoTMG grammar path required");
    std::vector<std::string> argv{std::move(executable),"--full","--render",
                                  "--max-input",std::to_string(limits.input_bytes),
                                  "--max-output",std::to_string(limits.output_bytes)};
    if(!plugin_path.empty()){argv.emplace_back("--plugin");argv.push_back(std::move(plugin_path));}
    argv.emplace_back("--");
    argv.emplace_back("translate");
    argv.push_back(std::move(grammar_path));
    argv.emplace_back("-");
    return process_parser(std::move(name),std::move(argv),limits);
}
}
