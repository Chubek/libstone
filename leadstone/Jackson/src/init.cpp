#include "dombuild/init.h"
#include <fstream>
#include <sys/stat.h>
#include <filesystem>
#include <iomanip>

namespace dombuild {

ProjectInitializer::ProjectInitializer(const InitOptions &opts) : opts_(opts) {}

ProjectInitializer::~ProjectInitializer() = default;

bool ProjectInitializer::initialize() {
    const auto base = std::filesystem::path(opts_.output_dir.empty() ? "." : opts_.output_dir);
    if (std::filesystem::exists(base / "DOMBuildFile")) return false;
    if (!create_directory_structure()) return false;
    if (!create_dom_build_file()) return false;
    if (!create_source_stub()) return false;
    if (!create_config_files()) return false;
    return true;
}

bool ProjectInitializer::create_directory_structure() {
    std::string base = opts_.output_dir.empty() ? "." : opts_.output_dir;
    mkdir((base + "/src").c_str(), 0755);
    mkdir((base + "/dombuild").c_str(), 0755);
    mkdir((base + "/dombuild/config").c_str(), 0755);
    mkdir((base + "/dombuild/meta").c_str(), 0755);
    mkdir((base + "/dombuild/profiles").c_str(), 0755);
    mkdir((base + "/dombuild/stdlib").c_str(), 0755);
    mkdir((base + "/dombuild/stdprofile").c_str(), 0755);
    mkdir((base + "/build").c_str(), 0755);
    mkdir((base + "/build/direct").c_str(), 0755);
    mkdir((base + "/build/meta").c_str(), 0755);
    mkdir((base + "/build/cache").c_str(), 0755);
    mkdir((base + "/build/tmp").c_str(), 0755);
    return true;
}

bool ProjectInitializer::create_dom_build_file() {
    std::string path = (opts_.output_dir.empty() ? "." : opts_.output_dir) + "/DOMBuildFile";
    std::ofstream out(path);
    if (!out) return false;

    std::string name = opts_.name.empty() ? "myproject" : opts_.name;
    std::string lang = opts_.language.empty() ? "c" : opts_.language;
    std::string ext = lang == "rust" ? "rs" : lang == "cpp" || lang == "c++" ? "cpp" : lang == "python" ? "py" : "c";

    out << "project \"" << name << "\" {\n";
    out << "    overarching_language = \"" << lang << "\"\n\n";

    out << "    option build_type = \"debug\"\n\n";

    out << "    buildlet \"" << name << "\" {\n";
    out << "        kind = \"executable\"\n";
    out << "        language = \"" << lang << "\"\n";
    out << "        sources = [\"src/main." << ext << "\"]\n";
    out << "        output = \"" << name << "\"\n";
    out << "    }\n\n";

    out << "    default = [\"" << name << "\"]\n";
    out << "}\n";

    return true;
}

bool ProjectInitializer::create_source_stub() {
    std::string base = opts_.output_dir.empty() ? "." : opts_.output_dir;
    std::string lang = opts_.language.empty() ? "c" : opts_.language;
    std::string ext = "c";
    std::string content = "#include <stdio.h>\n\nint main(void) {\n    printf(\"Hello from DOMBuild!\\n\");\n    return 0;\n}\n";

    if (lang == "rust") {
        ext = "rs";
        content = "fn main() {\n    println!(\"Hello from DOMBuild!\");\n}\n";
    } else if (lang == "cpp" || lang == "c++") {
        ext = "cpp";
        content = "#include <iostream>\n\nint main() {\n    std::cout << \"Hello from DOMBuild!\" << std::endl;\n    return 0;\n}\n";
    } else if (lang == "python") {
        ext = "py";
        content = "#!/usr/bin/env python3\n\ndef main():\n    print(\"Hello from DOMBuild!\")\n\nif __name__ == \"__main__\":\n    main()\n";
    }

    std::string path = base + "/src/main." + ext;
    std::ofstream out(path);
    if (!out) return false;
    out << content;
    return true;
}

bool ProjectInitializer::create_config_files() {
    std::string base = opts_.output_dir.empty() ? "." : opts_.output_dir;

    std::ofstream gitignore(base + "/.gitignore");
    if (gitignore) {
        gitignore << "build/\n";
    }

    return true;
}

bool ProjectInitializer::create_profiles() {
    return true;
}

} // namespace dombuild
