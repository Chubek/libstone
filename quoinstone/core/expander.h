#ifndef DOMTEX_CORE_EXPANDER_H
#define DOMTEX_CORE_EXPANDER_H

#include <string>
#include <string_view>
#include <unordered_map>
#include <functional>
#include <vector>

namespace domtex {

struct Token;

class Expander {
public:
    Expander();

    // Register a macro
    void define(const std::string& name, const std::string& replacement,
                const std::vector<std::string>& params = {});

    // Expand a token sequence
    std::string expand(const std::string& input);

    // Check if a name is defined
    bool is_defined(const std::string& name) const;

    // Expand a single control sequence
    std::string expand_cs(const std::string& name);

    // e-TeX: protected macros
    void define_protected(const std::string& name, const std::string& replacement);

    // e-TeX: \expanded primitive
    std::string expanded(const std::string& input);

private:
    struct Macro {
        std::string replacement;
        std::vector<std::string> params;
        bool is_protected = false;
        bool is_long = false;
    };
    std::unordered_map<std::string, Macro> macros_;
};

} // namespace domtex

#endif
