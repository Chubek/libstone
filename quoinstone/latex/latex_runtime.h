#ifndef DOMTEX_LATEX_RUNTIME_H
#define DOMTEX_LATEX_RUNTIME_H

#include <memory>
#include <string>

namespace domtex {

class Engine;
class ExtensionManager;
class DomscriptBindings;

class LatexRuntime {
public:
    explicit LatexRuntime(Engine& engine);
    ~LatexRuntime();

    void install();
    bool compile_file(const std::string& path);
    bool compile_string(const std::string& source);

    bool load_package(const std::string& package_name,
                      const std::string& options = "");
    std::string preprocess_packages(const std::string& source,
                                    const std::string& source_name = "<latex>");

    ExtensionManager& extensions();
    DomscriptBindings& domscript();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
