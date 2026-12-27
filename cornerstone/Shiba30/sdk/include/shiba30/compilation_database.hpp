#pragma once
#include <filesystem>
#include <shiba30/sdk.hpp>
namespace shiba30 {
struct compile_command {
    std::filesystem::path directory, file;
    std::vector<string> arguments;
    string command, output;
};
class compilation_database {
    std::map<std::filesystem::path, std::vector<compile_command>> commands;

  public:
    void add(compile_command cmd) {
        if (cmd.directory.empty() || cmd.file.empty() ||
            (cmd.arguments.empty() && cmd.command.empty()))
            throw error("invalid compilation command");
        auto key = (cmd.directory / cmd.file).lexically_normal();
        commands[key].push_back(std::move(cmd));
    }
    // Accept a parsed nlohmann::json-compatible DOM without forcing a JSON dependency on SDK users.
    template <class Json> static compilation_database from_json(const Json &rows) {
        if (!rows.is_array())
            throw error("expected compilation database array");
        compilation_database db;
        for (const auto &r : rows) {
            compile_command c;
            c.directory = r.at("directory").template get<string>();
            c.file = r.at("file").template get<string>();
            if (r.contains("arguments"))
                c.arguments = r.at("arguments").template get<std::vector<string>>();
            if (r.contains("command"))
                c.command = r.at("command").template get<string>();
            if (r.contains("output"))
                c.output = r.at("output").template get<string>();
            db.add(std::move(c));
        }
        return db;
    }
    std::vector<compile_command> lookup(const std::filesystem::path &file) const {
        auto it = commands.find(file.lexically_normal());
        return it == commands.end() ? std::vector<compile_command>{} : it->second;
    }
};
} // namespace shiba30
