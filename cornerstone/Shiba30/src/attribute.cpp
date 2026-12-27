#include <shiba30/attribute.hpp>
#include "internal.hpp"
#include "shiba30_features.h"
#if SHIBA30_ENABLE_NATIVE_PLUGINS
#include <dynload.hpp>
#endif
#include <liblr/PEG.hpp>

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <memory>

namespace shiba30::attributes {
namespace detail {
namespace lr = ::firestone::lr;
using expr = lr::PEGExpression;

inline const lr::PEG& grammar() {
    static const auto peg = [] {
        lr::Grammar g;
        const auto start = g.nonterminal("attributes");
        const auto standard = g.nonterminal("standard");
        const auto gnu = g.nonterminal("gnu");
        const auto msvc = g.nonterminal("msvc");
        const auto using_scope = g.nonterminal("using-scope");
        const auto scoped_name = g.nonterminal("scoped-name");
        const auto name = g.nonterminal("name");
        const auto standard_entry = g.nonterminal("standard-entry");
        const auto vendor_entry = g.nonterminal("vendor-entry");
        const auto arguments = g.nonterminal("arguments");
        const auto balanced = g.nonterminal("balanced");
        const auto token = [&](const char* spelling) { return expr::token(g.terminal(spelling)); };

        const auto lparen = token("("), rparen = token(")");
        const auto lsquare = token("["), rsquare = token("]");
        const auto lbrace = token("{"), rbrace = token("}");
        const auto comma = token(","), colon = token(":"), scope = token("::");
        const auto ellipsis = token("...");
        const auto identifier = token("identifier"), using_kw = token("using");
        const auto gnu_kw = token("__attribute__"), msvc_kw = token("__declspec");
        const auto other = token("other");
        const auto rule = expr::rule;
        const auto opt = expr::optional;
        const auto seq = expr::sequence;
        const auto alt = expr::choice;
        const auto many = expr::repeat;

        // Standard and GNU attribute lists both allow empty entries.
        const auto list = [&](lr::Symbol entry) {
            return seq({opt(rule(entry)), many(seq({comma, opt(rule(entry))}))});
        };
        const auto delimited = [&](expr left, expr right) {
            return seq({left, many(rule(balanced)), right});
        };

        g.setStart(start);
        return lr::PEG(std::move(g), {
            {start, seq({expr::oneOrMore(alt({rule(standard), rule(gnu), rule(msvc)})),
                         expr::end()})},
            {standard, seq({lsquare, lsquare, opt(rule(using_scope)), list(standard_entry),
                            rsquare, rsquare})},
            {gnu, seq({gnu_kw, lparen, lparen, list(vendor_entry), rparen, rparen})},
            {msvc, seq({msvc_kw, lparen, rule(vendor_entry),
                        many(seq({opt(comma), rule(vendor_entry)})), rparen})},
            {using_scope, seq({using_kw, rule(name), colon})},
            {scoped_name, seq({rule(name), scope})},
            {name, alt({identifier, using_kw, gnu_kw, msvc_kw})},
            {standard_entry, seq({opt(rule(scoped_name)), rule(name), opt(rule(arguments)),
                                  opt(ellipsis)})},
            {vendor_entry, seq({rule(name), opt(rule(arguments))})},
            {arguments, delimited(lparen, rparen)},
            {balanced, alt({rule(arguments), delimited(lsquare, rsquare),
                            delimited(lbrace, rbrace), identifier, using_kw, gnu_kw, msvc_kw,
                            comma, colon, scope, ellipsis, other})},
        }, true);
    }();
    return peg;
}

inline bool digit(unsigned char ch) { return ch >= '0' && ch <= '9'; }
inline bool identifier_start(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch >= 128;
}
inline bool identifier_part(unsigned char ch) { return identifier_start(ch) || digit(ch); }

struct token_span { std::size_t begin, end; };

// Only the lexical distinctions needed by the PEG are retained. The source
// buffer remains the authority for argument spelling and byte offsets.
inline void tokenize(std::string_view text, std::size_t origin, std::vector<lr::Symbol>& tokens,
                     std::vector<token_span>& spans) {
    const auto& g = grammar().grammar();
    for (std::size_t pos = 0; pos < text.size();) {
        const auto begin = pos;
        const auto rest = text.substr(pos);
        const char ch = text[pos++];
        if (std::string_view(" \t\r\n\v\f").find(ch) != std::string_view::npos) continue;
        if (rest.starts_with("//")) {
            pos = text.find_first_of("\r\n", pos + 1);
            if (pos == std::string_view::npos) break;
            continue;
        }
        if (rest.starts_with("/*")) {
            const auto end = text.find("*/", pos + 1);
            if (end == std::string_view::npos) throw parse_error(origin + begin);
            pos = end + 2;
            continue;
        }

        auto terminal = std::string_view("other");
        // Encoding prefixes are irrelevant to the grammar, except for raw strings.
        auto literal = rest;
        if (literal.starts_with("u8")) literal.remove_prefix(2);
        else if (ch == 'u' || ch == 'U' || ch == 'L') literal.remove_prefix(1);
        if (literal.starts_with("R\"")) {
            const auto header = literal.substr(2);
            const auto open = header.find_first_of("() \t\v\f\r\n\\");
            if (open > 16 || header[open] != '(') throw parse_error(origin + begin);
            const auto close = ")" + std::string(header.substr(0, open)) + "\"";
            const auto end = header.find(close, open + 1);
            if (end == std::string_view::npos) throw parse_error(origin + begin);
            pos = text.size() - header.size() + end + close.size();
        } else if (!literal.empty() && (literal.front() == '\'' || literal.front() == '"')) {
            const char quote = literal.front();
            pos = text.size() - literal.size() + 1;
            while (pos < text.size() && text[pos] != quote) {
                if (text[pos] == '\r' || text[pos] == '\n') throw parse_error(origin + pos);
                if (text[pos++] == '\\' && pos < text.size()) {
                    if (text[pos] == '\r' && pos + 1 < text.size() && text[pos + 1] == '\n')
                        ++pos;
                    ++pos;
                }
            }
            if (pos == text.size()) throw parse_error(origin + begin);
            ++pos;
        } else if (identifier_start(ch)) {
            while (pos < text.size() && identifier_part(text[pos])) ++pos;
            const auto word = text.substr(begin, pos - begin);
            if (word == "__attribute" || word == "__attribute__") terminal = "__attribute__";
            else if (word == "using" || word == "__declspec") terminal = word;
            else terminal = "identifier";
        } else if (digit(ch) || (ch == '.' && pos < text.size() && digit(text[pos]))) {
            while (pos < text.size() &&
                   (identifier_part(text[pos]) || text[pos] == '.' ||
                    (text[pos] == '\'' && pos + 1 < text.size() && identifier_part(text[pos + 1]))))
                ++pos;
        } else if (rest.starts_with("::") || rest.starts_with("...")) {
            terminal = rest.substr(0, ch == ':' ? 2 : 3);
            pos = begin + terminal.size();
        } else if (std::string_view("()[]{},:").find(ch) != std::string_view::npos) {
            terminal = rest.substr(0, 1);
        }
        tokens.push_back(*g.findTerminal(terminal));
        spans.push_back({begin, pos});
    }
}

struct output_buffer {
    std::string text;
    bool failed = false;

    static int write(void* user, const void* data, std::size_t size) noexcept {
        auto& self = *static_cast<output_buffer*>(user);
        if (self.failed || (!data && size)) {
            self.failed = true;
            return 0;
        }
        try {
            if (size) self.text.append(static_cast<const char*>(data), size);
            return 1;
        } catch (...) {
            self.failed = true;
            return 0;
        }
    }
};
} // namespace detail

std::vector<attribute> parse(std::string_view text, std::size_t origin) {
    if (text.size() > std::numeric_limits<std::size_t>::max() - origin)
        throw std::overflow_error("attribute source span overflow");
    const auto& peg = detail::grammar();
    std::vector<detail::lr::Symbol> tokens;
    std::vector<detail::token_span> spans;
    detail::tokenize(text, origin, tokens, spans);
    std::size_t farthest;
    auto parsed = peg.parsePrefix(tokens, 0, &farthest, nullptr, 256);
    if (!parsed) throw parse_error(origin + (farthest < spans.size() ? spans[farthest].begin
                                                                    : text.size()));

    const auto tag = [&](const detail::lr::ParseNode& n) -> const std::string& {
        return peg.grammar().symbols()[n.symbol].name;
    };
    const auto spelling = [&](const detail::lr::ParseNode& n) {
        const auto begin = spans[n.begin].begin;
        return text.substr(begin, spans[n.end - 1].end - begin);
    };
    std::vector<attribute> results;
    for (const auto& list : parsed->children) {
        const auto style = tag(list) == "standard" ? syntax::standard
                         : tag(list) == "gnu" ? syntax::gnu : syntax::msvc;
        std::string_view inherited_scope;
        for (const auto& entry : list.children) {
            if (tag(entry) == "using-scope") {
                inherited_scope = spelling(entry.children[1]);
                continue;
            }
            if (tag(entry) != "standard-entry" && tag(entry) != "vendor-entry") continue;
            attribute result;
            result.style = style;
            result.scope = inherited_scope;
            result.begin = origin + spans[entry.begin].begin;
            result.end = origin + spans[entry.end - 1].end;
            for (const auto& part : entry.children) {
                if (tag(part) == "scoped-name") {
                    if (!inherited_scope.empty()) throw parse_error(result.begin);
                    result.scope = spelling(part.children.front());
                } else if (tag(part) == "name") {
                    result.name = spelling(part);
                } else if (tag(part) == "arguments") {
                    const auto begin = spans[part.begin].end;
                    result.arguments.emplace(text.substr(begin, spans[part.end - 1].begin - begin));
                } else if (tag(part) == "...") {
                    result.pack_expansion = true;
                }
            }
            results.push_back(std::move(result));
        }
    }
    return results;
}

std::vector<attribute> collect(const sh_context* context) {
    if (!context) throw std::invalid_argument("null Shiba30 context");
    if (sh_root(context, SH_AST) == SH_NONE) return {};
    struct walk_state {
        std::string_view source;
        std::vector<attribute> results;
        std::vector<sh_id> path;
        std::exception_ptr failure;
    };
    std::size_t size;
    const auto* source = sh_source(context, &size);
    walk_state state{std::string_view(source, size), {}, {}, {}};
    const auto visit = [](void* user, sh_id id, const sh_node* node, std::size_t depth) noexcept {
        auto& state = *static_cast<walk_state*>(user);
        try {
            state.path.resize(depth);
            if (std::string_view(node->kind) == "attribute") {
                if (node->end > state.source.size() || node->begin > node->end)
                    throw std::runtime_error("invalid attribute AST span");
                for (auto& value : parse(state.source.substr(node->begin, node->end - node->begin),
                                         node->begin)) {
                    value.node = id;
                    value.owner = depth ? state.path.back() : SH_NONE;
                    state.results.push_back(std::move(value));
                }
            }
            state.path.push_back(id);
            return 1;
        } catch (...) {
            state.failure = std::current_exception();
            return 0;
        }
    };
    if (!sh_walk(context, SH_AST, visit, &state)) {
        if (state.failure) std::rethrow_exception(state.failure);
        throw std::runtime_error("could not walk Shiba30 AST");
    }
    std::stable_sort(state.results.begin(), state.results.end(),
                     [](const auto& left, const auto& right) { return left.begin < right.begin; });
    return state.results;
}

registry& registry::on(syntax style, std::string_view qualified_name, handler semantic) {
    if (qualified_name.empty() || !semantic)
        throw std::invalid_argument("invalid Shiba30 attribute handler");
    handlers_.insert_or_assign({style, std::string(qualified_name)}, std::move(semantic));
    return *this;
}

registry& registry::on_ccamr(syntax style, std::string_view name, std::string script) {
    if (!sh_has_capability("script.lua")) throw std::runtime_error("Lua adapter unavailable in this build");
    return on_script(style, name, std::move(script), sh_lua);
}

registry& registry::on_xtl(syntax style, std::string_view name, std::string script) {
    if (!sh_has_capability("script.tcl")) throw std::runtime_error("Tcl adapter unavailable in this build");
    return on_script(style, name, std::move(script), sh_tcl);
}

registry& registry::on_library(syntax style, std::string_view name, std::string_view path,
                               std::string_view symbol) {
#if SHIBA30_ENABLE_NATIVE_PLUGINS
    if (name.empty()) throw std::invalid_argument("invalid Shiba30 attribute handler");
    if (path.empty() || symbol.empty() || path.find('\0') != path.npos ||
        symbol.find('\0') != symbol.npos)
        throw std::invalid_argument("invalid Shiba30 attribute library path or symbol");
    auto library = std::make_shared<tdyn::Library>(tdyn::Library::open(path));
    const auto entry = library->symbol<library_handler_v1>(symbol);
    if (!entry) throw std::runtime_error("null Shiba30 attribute library entry point");
    return on(style, name, [library = std::move(library), entry](const attribute& value,
                                                                sh_context* context) {
        if (context && !sh_policy_allows(context, SH_ALLOW_NATIVE))
            throw std::runtime_error("native plugins denied by trust policy");
        const library_request_v1 request{
            static_cast<std::uint32_t>(value.style), value.scope.c_str(), value.name.c_str(),
            value.arguments ? value.arguments->data() : nullptr,
            value.arguments ? value.arguments->size() : 0,
            value.begin, value.end, value.node, value.owner, value.pack_expansion,
        };
        detail::output_buffer out;
        std::array<char, 1024> error{};
        if (entry(context, &request, out.write, &out, error.data(), error.size()) != 1 ||
            out.failed) {
            error.back() = '\0';
            throw std::runtime_error(error.front() ? error.data() :
                                     "Shiba30 attribute library handler failed");
        }
        return out.text;
    });
#else
    (void)style; (void)name; (void)path; (void)symbol;
    throw std::runtime_error("native plugins unavailable in this build");
#endif
}

std::optional<std::string> registry::invoke(const attribute& value, sh_context* context) const {
    const auto found = handlers_.find({value.style, value.qualified_name()});
    if (found == handlers_.end()) return std::nullopt;
    return found->second(value, context);
}

registry& registry::on_script(syntax style, std::string_view name, std::string script,
                              sh_script_fn run) {
    if (script.find('\0') != script.npos)
        throw std::invalid_argument("NUL byte in Shiba30 attribute script");
    return on(style, name, [script = std::move(script), run](const attribute& value,
                                                            sh_context* context) {
        if (context && context->no_scripts)
            throw std::runtime_error("script extensions disabled");
        const auto name = value.qualified_name();
        const char* file = nullptr;
        std::size_t line = 0;
        if (context) sh_location(context, value.begin, &file, &line);
        const sh_script_data data{
            file, context ? sh_source(context, nullptr) : nullptr, name.c_str(), line, context,
            value.arguments ? value.arguments->data() : nullptr,
            value.arguments ? value.arguments->size() : 0,
        };
        detail::output_buffer out;
        std::array<char, 1024> error{};
        if (!run(script.c_str(), &data, out.write, &out, error.data(), error.size()) ||
            out.failed)
            throw std::runtime_error(error.front() ? error.data() : "attribute script failed");
        return out.text;
    });
}

} // namespace shiba30::attributes
