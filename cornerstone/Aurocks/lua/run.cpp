// Standalone CCAMR host for the Aurocks Lua authoring library.
#include <ccamr/ccamr.hpp>

#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: laurocks-ccamr LAUROCKS.LUA PROFILE.LUA OUTPUT-DIRECTORY\n";
        return 2;
    }
    try {
        namespace fs = std::filesystem;
        const auto library = fs::absolute(argv[1]).lexically_normal();
        const auto profile = fs::absolute(argv[2]).lexically_normal();
        const auto output = fs::absolute(argv[3]).lexically_normal();
        if (!fs::is_directory(output)) {
            std::cerr << "laurocks-ccamr: output directory does not exist: " << output << '\n';
            return 1;
        }

        ccamr::stdlib::HostPolicy policy;
        policy.allow_io = true;
        policy.read_roots = {library.string(), profile.string()};
        policy.write_roots = {output.string()};
        ccamr::StateOptions options;
        options.capabilities = policy.to_capabilities();
        ccamr::State state(options);
        if (!state.set_global("laurocks_module", ccamr::Value(library.generic_string())) ||
            !state.set_global("laurocks_profile", ccamr::Value(profile.generic_string())) ||
            !state.set_global("laurocks_output", ccamr::Value((output / "").generic_string()))) {
            std::cerr << "laurocks-ccamr: could not initialize the Lua state\n";
            return 1;
        }

        (void)ccamr::run(state, R"lua(
            local laurocks = assert(loadfile(laurocks_module, "t"))()
            local input = assert(io.open(laurocks_profile, "rb"))
            local source = assert(input:read("*a"))
            assert(input:close())
            local files = laurocks.plan(source, "@" .. laurocks_profile)
            for _, artifact in ipairs(files) do
                local path = laurocks_output .. artifact.path
                assert(path ~= laurocks_module and path ~= laurocks_profile,
                    "sink would overwrite Lua input: " .. artifact.path)
            end
            for _, artifact in ipairs(files) do
                local file = assert(io.open(laurocks_output .. artifact.path, "wb"))
                assert(file:write(artifact.content))
                assert(file:close())
            end
        )lua");
    } catch (const std::exception& error) {
        std::cerr << "laurocks-ccamr: " << error.what() << '\n';
        return 1;
    }
}
