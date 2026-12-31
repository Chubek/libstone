#ifndef SKEMATA_SKEMATA_HPP
#define SKEMATA_SKEMATA_HPP

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace skemata {

using Properties = std::map<std::string, std::string>;

struct Format {
    std::string name;
    Properties aspects;
};

// Parse SkML source, check its DX-A declarations, or lower it to Dynamo IR.
Format parse(std::string_view input);
void validate_format(const Format& format);
std::string lower_ir(const Format& format);

enum class Action { serialize, deserialize, validate, generate };
using Operation = std::function<std::string(Action, const Format&, std::string_view)>;

class Engine {
public:
    void register_operation(std::string name, Operation operation);
    std::string run(Action action, const Format& format, std::string_view input) const;

private:
    std::map<std::string, Operation, std::less<>> operations_;
};

void load_plugin(Engine& engine, const std::filesystem::path& path);
std::optional<std::string> plugin_idl(const std::filesystem::path& path);
void load_script_extension(Engine& engine, const std::filesystem::path& path);

std::vector<std::filesystem::path> path_list(std::string_view paths);
std::optional<std::filesystem::path> find_spec(
    std::string_view name, const std::vector<std::filesystem::path>& directories);

} // namespace skemata

#endif
