#pragma once
#include <kernir/model.hpp>
#include <functional>
#include <filesystem>
#include <optional>

namespace millstone::kerncc {
using am8::kernir::Module;
using am8::kernir::Error;
using am8::kernir::Json;
enum class Preset { OneAndDone, EverLasting };
struct Parameters {
    Preset preset = Preset::OneAndDone;
    am8::kernir::Limits limits;
    bool collect_analysis = false;
    bool retain_filter_history = false;
    bool allow_system_includes = false;
    bool allow_incomplete_semantics = false;
    bool export_static_inline = true;
    unsigned native_optimization = 0;
    std::vector<std::string> includes, defines, exports;
    static Parameters one_and_done();
    static Parameters ever_lasting();
};
struct Input {
    std::string name, filename, bytes;
};
struct Filter {
    std::string name;
    // Trusted host callback, executed in registration order. Throw to reject.
    std::function<std::string(const Input&)> apply;
};
struct Filtered {
    Input input;
    Json history = Json::array();
};
Filtered apply_filters(Input, const Parameters&, const std::vector<Filter>&);
class Compiler {
    Parameters parameters_;
    std::vector<Filter> filters_;
public:
    explicit Compiler(Parameters p = Parameters::one_and_done()) : parameters_(std::move(p)) {}
    const Parameters& parameters() const noexcept { return parameters_; }
    void parameters(Parameters p) { parameters_=std::move(p); }
    void add_filter(Filter f);
    // Discards registered callbacks; does not change parameters.
    void clear_filters() noexcept { filters_.clear(); }
    Module compile(Input input) const;
    Module compile_file(const std::filesystem::path&, std::string name = {}) const;
};
std::string read_file(const std::filesystem::path&, std::size_t limit);
void write_file(const std::filesystem::path&, std::string_view);
} // namespace millstone::kerncc
