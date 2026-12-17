#include "detail.hpp"

#include <charconv>
#include <cctype>
#include <sstream>

namespace mlvm::ilkern::detail {
namespace {

class LuaLiterals {
public:
    explicit LuaLiterals(std::string_view input) : input(input) {}

    void evaluate(mlvm_k_value *emitted, mlvm_k_value *symbols);

private:
    void whitespace();
    bool take(char token);
    void expect(char token);
    std::string quoted();
    Value literal();
    std::string_view identifier();

    std::string_view input;
};

void LuaLiterals::whitespace()
{
    while (!input.empty()) {
        if (std::isspace(static_cast<unsigned char>(input.front()))) {
            input.remove_prefix(1);
        } else if (input.starts_with("--")) {
            const auto line = input.find('\n');
            input.remove_prefix(line == std::string_view::npos ? input.size() : line);
        } else {
            break;
        }
    }
}

bool LuaLiterals::take(char token)
{
    whitespace();
    if (input.empty() || input.front() != token)
        return false;
    input.remove_prefix(1);
    return true;
}

void LuaLiterals::expect(char token)
{
    if (!take(token))
        throw std::invalid_argument(std::string("expected '") + token + "' in ldomil call");
}

std::string LuaLiterals::quoted()
{
    const char quote = input.front();
    input.remove_prefix(1);
    std::string value;
    while (!input.empty()) {
        char ch = input.front();
        input.remove_prefix(1);
        if (ch == quote)
            return value;
        if (ch == '\\' && !input.empty()) {
            ch = input.front();
            input.remove_prefix(1);
            switch (ch) {
            case 'n': ch = '\n'; break;
            case 'r': ch = '\r'; break;
            case 't': ch = '\t'; break;
            case '\\': case '"': case '\'': break;
            default: throw std::invalid_argument("unsupported string escape in ldomil call");
            }
        }
        value.push_back(ch);
    }
    throw std::invalid_argument("unterminated string in ldomil call");
}

std::string_view LuaLiterals::identifier()
{
    size_t i = 0;
    while (i < input.size() &&
           (std::isalnum(static_cast<unsigned char>(input[i])) || input[i] == '_'))
        ++i;
    const auto value = input.substr(0, i);
    input.remove_prefix(i);
    return value;
}

Value LuaLiterals::literal()
{
    whitespace();
    if (input.empty())
        throw std::invalid_argument("missing argument in ldomil call");
    if (input.front() == '\'' || input.front() == '"')
        return string(quoted());
    const auto end = input.find_first_of(",)} \t\r\n");
    const auto token = input.substr(0, end);
    input.remove_prefix(token.size());
    if (token == "true" || token == "false")
        return boolean(token == "true");
    if (token == "nil")
        return clone(nullptr);
    if (!token.empty()) {
        long long integral;
        const auto *last = token.data() + token.size();
        const auto parsed_integer = std::from_chars(token.data(), last, integral);
        if (parsed_integer.ec == std::errc{} && parsed_integer.ptr == last)
            return integer(integral);
        double decimal;
        const auto parsed_number = std::from_chars(token.data(), last, decimal);
        if (parsed_number.ec == std::errc{} && parsed_number.ptr == last &&
            token.find_first_of(".eE") != std::string_view::npos)
            return owned(mlvm_k_number(decimal));
    }
    throw std::invalid_argument("the built-in Lua evaluator accepts only literal arguments");
}

std::string scalar(const mlvm_k_value *value)
{
    switch (value->kind) {
    case MLVM_K_STRING: return value->as.string;
    case MLVM_K_INTEGER: return std::to_string(value->as.integer);
    case MLVM_K_NUMBER: {
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream << value->as.number;
        return stream.str();
    }
    case MLVM_K_BOOL: return value->as.boolean ? "true" : "false";
    default: return "nil";
    }
}

std::string assembly_string(std::string_view value)
{
    std::string result = "\"";
    for (const char ch : value) {
        switch (ch) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default: result += ch; break;
        }
    }
    return result + '"';
}

void LuaLiterals::evaluate(mlvm_k_value *emitted, mlvm_k_value *symbols)
{
    whitespace();
    while (!input.empty()) {
        if (!input.starts_with("ldomil."))
            throw std::invalid_argument("the built-in Lua evaluator accepts only ldomil calls");
        input.remove_prefix(sizeof("ldomil.") - 1);
        const auto method = identifier();
        expect('(');
        if (method == "emit_bytes") {
            expect('{');
            std::string line = ".byte ";
            while (!take('}')) {
                const auto byte = literal();
                if (byte->kind != MLVM_K_INTEGER)
                    throw std::invalid_argument("emit_bytes requires integers");
                if (line != ".byte ")
                    line += ", ";
                line += scalar(byte.get());
                if (take('}'))
                    break;
                expect(',');
            }
            expect(')');
            push(emitted, string(line));
        } else {
            std::vector<Value> args;
            if (!take(')')) {
                do {
                    args.push_back(literal());
                    if (take(')'))
                        break;
                    expect(',');
                } while (true);
            }
            if (method == "define" && args.size() == 2) {
                const auto name = scalar(args[0].get());
                put(symbols, name, std::move(args[1]));
            } else if (method == "emit" && !args.empty()) {
                std::string line = scalar(args.front().get());
                for (size_t i = 1; i < args.size(); ++i)
                    line += " " + scalar(args[i].get());
                push(emitted, string(line));
            } else if (method == "emit_string" && (args.size() == 1 || args.size() == 2)) {
                const bool terminated = args.size() == 2 && args[1]->kind == MLVM_K_BOOL && args[1]->as.boolean;
                push(emitted, string((terminated ? ".asciiz " : ".ascii ") +
                                     assembly_string(scalar(args[0].get()))));
            } else if ((method == "emit_u8" || method == "emit_i8" || method == "emit_u16" ||
                        method == "emit_i16" || method == "emit_u32" || method == "emit_i32" ||
                        method == "emit_u64" || method == "emit_i64") &&
                       args.size() == 1 && args[0]->kind == MLVM_K_INTEGER) {
                push(emitted, string("." + std::string(method.substr(5)) + " " + scalar(args[0].get())));
            } else {
                throw std::invalid_argument("unsupported ldomil call or argument count: " + std::string(method));
            }
        }
        take(';');
        whitespace();
    }
}

} // namespace

Value metaprogramming(std::string_view kernel, std::string_view operation,
                      const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (kernel != "ilkern.metaprog.lua_bridge")
        return {};
    auto result = object();
    put(result.get(), "engine", string("builtin"));
    if (operation == "describe_bridge") {
        put(result.get(), "source_kernel", string(kernel));
        put(result.get(), "lua_engines", array());
        put(result.get(), "fallback", string("restricted-builtin"));
        auto feeds = array();
        push(feeds.get(), string("ilkern.frontend.directive_import"));
        push(feeds.get(), string("domil.textual.directives"));
        put(result.get(), "feeds", std::move(feeds));
        return result;
    }
    const auto *source = data(payload);
    const auto engine = text(get(source, "engine"), text(get(options, "engine"), "auto"));
    if (engine != "auto" && engine != "builtin")
        throw std::invalid_argument("only the built-in Lua evaluator is available");
    const auto *captures = get(source, "captures");
    auto symbols = captures && captures->kind == MLVM_K_OBJECT ? clone(captures) : object();
    auto emitted = array();
    LuaLiterals evaluator(text(get(source, "code"), text(get(payload, "code"))));
    evaluator.evaluate(emitted.get(), symbols.get());
    put(result.get(), "symbols", std::move(symbols));
    put(result.get(), "emitted", std::move(emitted));
    auto diagnostic = object();
    put(diagnostic.get(), "severity", string("warning"));
    put(diagnostic.get(), "code", string("lua-unavailable"));
    put(diagnostic.get(), "message", string("used the restricted built-in Lua evaluator"));
    auto diagnostics = array();
    push(diagnostics.get(), std::move(diagnostic));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

} // namespace mlvm::ilkern::detail
