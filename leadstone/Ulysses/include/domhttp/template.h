// template.h — Simple template engine
#ifndef DOMHTTP_TEMPLATE_H
#define DOMHTTP_TEMPLATE_H

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace domhttp {

class TemplateEngine {
public:
    explicit TemplateEngine(std::string template_dir = "./templates");

    std::string render(std::string_view name,
                       const std::unordered_map<std::string, std::string>& vars);

    std::string render_string(std::string_view source,
                              const std::unordered_map<std::string, std::string>& vars);

    void set_template_dir(std::string dir);

private:
    std::string load_file(std::string_view name);
    std::string render_source(std::string_view source,
                              const std::unordered_map<std::string, std::string>& vars,
                              std::vector<std::string>& include_stack);
    std::string render_template(std::string_view name,
                                const std::unordered_map<std::string, std::string>& vars,
                                std::vector<std::string>& include_stack);
    std::string template_dir_;
};

} // namespace domhttp

#endif
