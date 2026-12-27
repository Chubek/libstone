#pragma once

#include <shiba30.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shiba30::attributes {

enum class syntax : std::uint32_t {
    standard = SH_ATTRIBUTE_STANDARD, gnu = SH_ATTRIBUTE_GNU, msvc = SH_ATTRIBUTE_MSVC
};

struct attribute {
    syntax style = syntax::standard;
    std::string scope, name;
    std::optional<std::string> arguments; // Exact bytes inside (); nullopt means no clause.
    bool pack_expansion = false;
    std::size_t begin = 0, end = 0; // Half-open byte span of this entry.
    sh_id node = SH_NONE, owner = SH_NONE; // AST attribute-list node and immediate parent.

    std::string qualified_name() const { return scope.empty() ? name : scope + "::" + name; }
};

struct parse_error : std::runtime_error {
    std::size_t offset;

    explicit parse_error(std::size_t at)
        : std::runtime_error("invalid attribute syntax at byte " + std::to_string(at)),
          offset(at) {}
};

// Parse one or more adjacent attribute lists from an isolated source slice,
// such as the span of a Shiba30 "attribute" AST node. Offsets include origin.
std::vector<attribute> parse(std::string_view text, std::size_t origin = 0);

// Discover attributes attached to the current AST, in prepared-source order.
// The parent can be a specifier list, declarator, statement, or other AST node.
std::vector<attribute> collect(const sh_context* context);

// Shared callbacks use the versioned C interface in shiba30.h.
using library_request_v1 = sh_attribute_request_v1;
using library_handler_v1 = sh_attribute_handler_v1;
inline constexpr char library_symbol_v1[] = SH_ATTRIBUTE_SYMBOL;

class registry {
public:
    using handler = std::function<std::string(const attribute&, sh_context*)>;

    // Exact spelling and style identify a handler. Re-registering replaces it.
    registry& on(syntax style, std::string_view qualified_name, handler semantic);

    // Scripts run in the SDK's fresh CCAMR (Lua) or Xtl (Tcl) interpreter.
    // shiba_argument is the qualified name; shiba_data contains the inner
    // argument bytes or an empty string. Interpreter output is returned.
    // A supplied context must allow script extensions.
    registry& on_ccamr(syntax style, std::string_view name, std::string script);
    registry& on_xtl(syntax style, std::string_view name, std::string script);

    // Each binding owns its trusted library for as long as it can call into it.
    registry& on_library(syntax style, std::string_view name, std::string_view path,
                         std::string_view symbol = library_symbol_v1);

    // Unknown attributes are left to the host. A registered handler may return
    // an empty response. A null context is useful for standalone invocations.
    // To apply attribute semantics during compilation, collect and invoke from
    // an SDK pass and interpret the response in that pass.
    std::optional<std::string> invoke(const attribute& value, sh_context* context = nullptr) const;

private:
    registry& on_script(syntax, std::string_view, std::string, sh_script_fn);
    std::map<std::pair<syntax, std::string>, handler> handlers_;
};

} // namespace shiba30::attributes
