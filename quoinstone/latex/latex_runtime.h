#ifndef QUOTEX_LATEX_RUNTIME_H
#define QUOTEX_LATEX_RUNTIME_H

#include <functional>
#include <memory>
#include <string>

namespace quotex {

class Engine;
class ExtensionManager;

class LatexRuntime {
public:
    explicit LatexRuntime(Engine& engine);
    ~LatexRuntime();

    void install();
    bool compile_file(const std::string& path);
    bool compile_string(const std::string& source);

    // Install an opt-in transform for trusted document sources. The callback
    // may use CCAMR or Xtl and runs before LaTeX normalization and validation.
    using SourceTransform = std::function<std::string(const std::string&)>;
    void set_source_transform(SourceTransform transform);

    bool load_package(const std::string& package_name,
                      const std::string& options = "");
    // Remove package directives handled by the native profile. Obsolete
    // bridge descriptors are reported as errors.
    std::string preprocess_packages(const std::string& source,
                                    const std::string& source_name = "<latex>");

    ExtensionManager& extensions();

private:
    bool compile_document(const std::string& source, const std::string& path);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
