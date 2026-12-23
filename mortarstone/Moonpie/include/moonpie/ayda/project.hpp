#pragma once

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "../codegen/xbyak_engine.hpp"
#include "../papermoon/pass_manager.hpp"
#include "../papermoon/semantic_analysis.hpp"
#include "../parser/pegtl_parser.hpp"
#include "../runtime/vm.hpp"
#include "../stencils/loader.hpp"

namespace moonpie::ayda {

struct BuildConfig {
    std::string compiler;
    std::string optimization;
    std::vector<std::string> flags;
};

struct ProjectManifest {
    std::string name;
    std::string version;
    std::vector<std::string> dependencies;
    std::vector<std::string> batteries;
    std::vector<std::string> papermoon_passes;
    std::vector<std::string> stencils;
    BuildConfig build;
};

struct BuildResult {
    std::filesystem::path project_root;
    std::filesystem::path manifest_path;
    std::filesystem::path source_path;
    std::filesystem::path artifact_path;
    std::filesystem::path native_image_path;
    ProjectManifest manifest;
    std::size_t statement_count {0};
    std::vector<std::string> applied_passes;
    std::vector<std::filesystem::path> resolved_stencils;
    std::vector<std::string> stencil_symbols;
    std::vector<std::string> used_stencil_symbols;
    runtime::LuaValue final_value {runtime::LuaValue::make_nil()};
};

class AydaError : public std::runtime_error {
public:
    explicit AydaError(const std::string& message)
        : std::runtime_error(message) {}
};

class ProjectManifestParser {
public:
    [[nodiscard]] ProjectManifest parse(std::string_view source) const {
        ProjectManifest manifest;
        enum class Section {
            Root,
            Dependencies,
            Batteries,
            PaperMoon,
            Passes,
            Stencils,
            Build,
            Flags,
            Ignore
        };

        Section section = Section::Root;
        Section parent_section = Section::Root;
        std::istringstream stream(std::string{source});
        std::string line;
        std::size_t line_number = 0;

        while (std::getline(stream, line)) {
            ++line_number;
            const auto trimmed = trim(line);
            if (trimmed.empty() || trimmed.starts_with('#')) {
                continue;
            }

            if (!starts_with_list_item(trimmed) && ends_with_colon(trimmed)) {
                const auto key = trim(trimmed.substr(0, trimmed.size() - 1));
                if (key == "dependencies") {
                    parent_section = Section::Root;
                    section = Section::Dependencies;
                    continue;
                }
                if (key == "batteries") {
                    parent_section = Section::Root;
                    section = Section::Batteries;
                    continue;
                }
                if (key == "papermoon") {
                    parent_section = Section::Root;
                    section = Section::PaperMoon;
                    continue;
                }
                if (key == "passes" && section == Section::PaperMoon) {
                    parent_section = Section::PaperMoon;
                    section = Section::Passes;
                    continue;
                }
                if (key == "stencils") {
                    parent_section = Section::Root;
                    section = Section::Stencils;
                    continue;
                }
                if (key == "build") {
                    parent_section = Section::Root;
                    section = Section::Build;
                    continue;
                }
                if (key == "flags" && section == Section::Build) {
                    parent_section = Section::Build;
                    section = Section::Flags;
                    continue;
                }
                parent_section = Section::Root;
                section = Section::Ignore;
                continue;
            }

            if (starts_with_list_item(trimmed)) {
                const auto value = trim(trimmed.substr(1));
                if (value.empty()) {
                    throw AydaError("empty list item at line " + std::to_string(line_number));
                }

                switch (section) {
                case Section::Dependencies:
                    manifest.dependencies.push_back(value);
                    break;
                case Section::Batteries:
                    manifest.batteries.push_back(value);
                    break;
                case Section::Passes:
                    manifest.papermoon_passes.push_back(value);
                    break;
                case Section::Stencils:
                    manifest.stencils.push_back(value);
                    break;
                case Section::Flags:
                    manifest.build.flags.push_back(value);
                    break;
                case Section::Ignore:
                    break;
                case Section::Root:
                case Section::PaperMoon:
                case Section::Build:
                    throw AydaError("unexpected list item at line " + std::to_string(line_number));
                }
                continue;
            }

            const auto colon = trimmed.find(':');
            if (colon == std::string::npos) {
                throw AydaError("invalid manifest entry at line " + std::to_string(line_number));
            }

            if (section == Section::Dependencies || section == Section::Batteries || section == Section::Passes ||
                section == Section::Stencils || section == Section::Flags) {
                section = parent_section;
            }

            if (section == Section::Ignore) {
                continue;
            }

            const auto key = trim(trimmed.substr(0, colon));
            const auto value = trim(trimmed.substr(colon + 1));

            if (section == Section::Root) {
                if (key == "name") {
                    manifest.name = value;
                } else if (key == "version") {
                    manifest.version = value;
                } else {
                    throw AydaError("unsupported root key at line " + std::to_string(line_number));
                }
                continue;
            }

            if (section == Section::Build) {
                if (key == "compiler") {
                    manifest.build.compiler = value;
                } else if (key == "optimization") {
                    manifest.build.optimization = value;
                } else {
                    throw AydaError("unsupported build key at line " + std::to_string(line_number));
                }
                continue;
            }

            throw AydaError("entry outside supported section at line " + std::to_string(line_number));
        }

        if (manifest.name.empty()) {
            throw AydaError("manifest name is required");
        }
        if (manifest.version.empty()) {
            throw AydaError("manifest version is required");
        }

        return manifest;
    }

    [[nodiscard]] ProjectManifest parse_file(const std::filesystem::path& path) const {
        std::ifstream input(path);
        if (!input) {
            throw AydaError("failed to open manifest: " + path.string());
        }

        std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        return parse(source);
    }

private:
    static bool starts_with_list_item(std::string_view value) {
        return !value.empty() && value.front() == '-';
    }

    static bool ends_with_colon(std::string_view value) {
        return !value.empty() && value.back() == ':';
    }

    static std::string trim(std::string_view value) {
        std::size_t begin = 0;
        while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
            ++begin;
        }

        std::size_t end = value.size();
        while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
            --end;
        }

        return std::string{value.substr(begin, end - begin)};
    }
};

inline std::string summarize_manifest(const ProjectManifest& manifest) {
    std::ostringstream output;
    output << "name: " << manifest.name << '\n';
    output << "version: " << manifest.version << '\n';
    output << "dependencies: " << manifest.dependencies.size() << '\n';
    output << "batteries: " << manifest.batteries.size() << '\n';
    output << "papermoon passes: " << manifest.papermoon_passes.size() << '\n';
    output << "stencils: " << manifest.stencils.size() << '\n';
    output << "compiler: " << manifest.build.compiler << '\n';
    output << "optimization: " << manifest.build.optimization << '\n';
    output << "flags: " << manifest.build.flags.size() << '\n';
    return output.str();
}

inline ProjectManifest make_default_manifest(std::string project_name) {
    ProjectManifest manifest;
    manifest.name = std::move(project_name);
    manifest.version = "0.1.0";
    manifest.build.compiler = "clang++";
    manifest.build.optimization = "O2";
    manifest.build.flags = {"-std=c++20"};
    manifest.papermoon_passes = {"constant-folding"};
    return manifest;
}

inline std::string serialize_manifest(const ProjectManifest& manifest) {
    std::ostringstream output;
    output << "name: " << manifest.name << '\n';
    output << "version: " << manifest.version << "\n\n";

    output << "dependencies:\n";
    for (const auto& dependency : manifest.dependencies) {
        output << "  - " << dependency << '\n';
    }
    output << '\n';

    output << "batteries:\n";
    for (const auto& battery : manifest.batteries) {
        output << "  - " << battery << '\n';
    }
    output << '\n';

    output << "build:\n";
    output << "  compiler: " << manifest.build.compiler << '\n';
    output << "  flags:\n";
    for (const auto& flag : manifest.build.flags) {
        output << "    - " << flag << '\n';
    }
    output << "  optimization: " << manifest.build.optimization << "\n\n";

    output << "papermoon:\n";
    output << "  passes:\n";
    for (const auto& pass : manifest.papermoon_passes) {
        output << "    - " << pass << '\n';
    }
    output << '\n';

    output << "stencils:\n";
    for (const auto& stencil : manifest.stencils) {
        output << "  - " << stencil << '\n';
    }

    return output.str();
}

inline void init_project(const std::filesystem::path& root, const std::string& name) {
    std::filesystem::create_directories(root);
    std::filesystem::create_directories(root / "src");

    const auto manifest = make_default_manifest(name);
    {
        std::ofstream manifest_file(root / "QaMR.yaml");
        if (!manifest_file) {
            throw AydaError("failed to write manifest in " + root.string());
        }
        manifest_file << serialize_manifest(manifest);
    }

    {
        std::ofstream main_file(root / "src" / "main.lua");
        if (!main_file) {
            throw AydaError("failed to write main.lua in " + root.string());
        }
        main_file << "local greeting = \"Hello from " << name << "!\"\n";
    }
}

inline std::filesystem::path find_project_source(const std::filesystem::path& root) {
    const auto src_main = root / "src" / "main.lua";
    if (std::filesystem::exists(src_main)) {
        return src_main;
    }

    const auto top_level_main = root / "main.lua";
    if (std::filesystem::exists(top_level_main)) {
        return top_level_main;
    }

    throw AydaError("failed to locate project source in " + root.string());
}

inline std::string summarize_build(const BuildResult& result) {
    std::ostringstream output;
    output << "name: " << result.manifest.name << '\n';
    output << "version: " << result.manifest.version << '\n';
    output << "source: " << result.source_path.string() << '\n';
    output << "statements: " << result.statement_count << '\n';
    output << "passes: " << result.applied_passes.size() << '\n';
    output << "stencils: " << result.resolved_stencils.size() << '\n';
    output << "used stencils: " << result.used_stencil_symbols.size() << '\n';
    output << "artifact: " << result.artifact_path.string() << '\n';
    output << "native image: " << result.native_image_path.string() << '\n';

    switch (result.final_value.type) {
    case runtime::LuaValue::Type::Nil:
        output << "result: nil\n";
        break;
    case runtime::LuaValue::Type::Boolean:
        output << "result: boolean\n";
        break;
    case runtime::LuaValue::Type::Number:
        output << "result: " << result.final_value.as_number() << '\n';
        break;
    case runtime::LuaValue::Type::String:
        output << "result: " << result.final_value.as_string() << '\n';
        break;
    }

    return output.str();
}

inline std::filesystem::path resolve_manifest_path(const std::filesystem::path& root, const std::string& entry) {
    const std::filesystem::path as_given(entry);
    if (as_given.is_absolute()) {
        return as_given;
    }
    return root / as_given;
}

inline std::vector<std::filesystem::path> resolve_stencils(
    const std::filesystem::path& root,
    const ProjectManifest& manifest) {
    std::vector<std::filesystem::path> resolved;
    resolved.reserve(manifest.stencils.size());
    for (const auto& stencil : manifest.stencils) {
        const auto path = resolve_manifest_path(root, stencil);
        if (!std::filesystem::exists(path)) {
            throw AydaError("stencil path does not exist: " + path.string());
        }
        resolved.push_back(path);
    }
    return resolved;
}

inline std::vector<std::string> collect_stencil_symbols(const std::vector<std::filesystem::path>& resolved_stencils) {
    std::vector<std::string> symbols;
    if (resolved_stencils.empty()) {
        return symbols;
    }

    const auto builtin = stencils::builtin_stencil_symbols();
    symbols.insert(symbols.end(), builtin.begin(), builtin.end());
    return symbols;
}

inline std::vector<stencils::StencilCode> extract_stencil_code(
    const std::vector<std::filesystem::path>& resolved_stencils,
    const std::vector<std::string>& stencil_symbols) {
    std::vector<stencils::StencilCode> extracted;
    if (resolved_stencils.empty()) {
        return extracted;
    }

    for (const auto& stencil_path : resolved_stencils) {
        if (stencil_path.extension() != ".o") {
            continue;
        }

        for (const auto& symbol : stencil_symbols) {
            try {
                extracted.push_back(stencils::load_stencil(stencil_path.string(), symbol));
            } catch (const stencils::StencilError&) {
            }
        }
    }

    return extracted;
}

inline std::vector<std::string> apply_configured_passes(ProgramNode& program, const ProjectManifest& manifest) {
    papermoon::PassManager pass_manager;
    std::vector<std::string> applied_passes;

    for (const auto& pass_name : manifest.papermoon_passes) {
        if (pass_name == "constant-folding") {
            pass_manager.register_pass(std::make_unique<papermoon::ConstantFoldPass>(), 10);
            applied_passes.push_back(pass_name);
            continue;
        }
        throw AydaError("unsupported PaperMoon pass: " + pass_name);
    }

    pass_manager.run_passes(&program);
    return applied_passes;
}

inline BuildResult build_project(const std::filesystem::path& root) {
    const auto manifest_path = root / "QaMR.yaml";
    ProjectManifestParser parser;
    const auto manifest = parser.parse_file(manifest_path);
    const auto source_path = find_project_source(root);

    std::ifstream input(source_path);
    if (!input) {
        throw AydaError("failed to open source: " + source_path.string());
    }

    const std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());

    std::unique_ptr<ProgramNode> program;
    try {
        program = moonpie::parser::parse(source);
    } catch (const std::exception& error) {
        throw AydaError("failed to parse project source: " + std::string(error.what()));
    }

    auto resolved_stencils = resolve_stencils(root, manifest);
    auto stencil_symbols = collect_stencil_symbols(resolved_stencils);
    auto extracted_stencils = extract_stencil_code(resolved_stencils, stencil_symbols);
    auto applied_passes = apply_configured_passes(*program, manifest);

    moonpie::papermoon::SemanticAnalyzer analyzer;
    analyzer.analyze(*program);
    if (!analyzer.ok()) {
        throw AydaError("semantic analysis failed: " + analyzer.diagnostics().front().message);
    }

    moonpie::runtime::LuaVM vm;
    vm.execute(*program);

    BuildResult result;
    result.project_root = root;
    result.manifest_path = manifest_path;
    result.source_path = source_path;
    result.manifest = manifest;
    result.statement_count = program->children.size();
    result.applied_passes = std::move(applied_passes);
    result.resolved_stencils = std::move(resolved_stencils);
    result.stencil_symbols = std::move(stencil_symbols);
    if (!vm.stack().empty()) {
        result.final_value = vm.stack().back();
    }

    const auto build_dir = root / "build";
    std::filesystem::create_directories(build_dir);
    result.artifact_path = build_dir / "moonpie.build.txt";

    std::ofstream artifact(result.artifact_path);
    if (!artifact) {
        throw AydaError("failed to write build artifact in " + build_dir.string());
    }
    artifact << summarize_build(result);

    moonpie::codegen::XbyakEngine engine;
    const auto image = engine.compile_image(*program, std::move(extracted_stencils));
    result.used_stencil_symbols = image.used_stencil_symbols;
    result.native_image_path = build_dir / "main.moonpie-image";
    std::ofstream image_file(result.native_image_path, std::ios::binary);
    if (!image_file) {
        throw AydaError("failed to write native image in " + build_dir.string());
    }
    const auto bytes = image.serialize();
    image_file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));

    return result;
}

} // namespace moonpie::ayda
