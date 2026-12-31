#include "scripting.hpp"
#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <cstdint>

namespace mlvm::ilkern::detail {
namespace {

struct Block {
    Value symbols;
    Value emitted = array();
};

std::string_view script_text(ex1_value value)
{
    return {value.as.string.data, value.as.string.size};
}

Value scalar(ex1_value value)
{
    switch (value.type) {
    case EX1_NIL: return clone(nullptr);
    case EX1_BOOL: return boolean(value.as.boolean);
    case EX1_I64: return integer(value.as.i64);
    case EX1_F64: return owned(mlvm_k_number(value.as.f64));
    case EX1_STRING: return string(script_text(value));
    default: throw std::invalid_argument("ldomil.define requires a scalar value");
    }
}

void return_nil(ex1_call *call)
{
    const ex1_value nil{EX1_NIL, {}};
    ex1_return(call, &nil);
}

void define(ex1_call *call, void *user, const ex1_value *args, size_t) noexcept
{
    try {
        auto& block = *static_cast<Block *>(user);
        const auto name = script_text(args[0]);
        if (name.empty())
            throw std::invalid_argument("ldomil.define requires a nonempty symbol name");
        put(block.symbols.get(), name, scalar(args[1]));
        return_nil(call);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

std::string assembly_string(std::string_view value)
{
    std::string result = "\"";
    for (const unsigned char ch : value) {
        switch (ch) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (ch < 32 || ch == 127) {
                result += '\\';
                result += char('0' + (ch >> 6));
                result += char('0' + ((ch >> 3) & 7));
                result += char('0' + (ch & 7));
            } else {
                result += static_cast<char>(ch);
            }
        }
    }
    return result + '"';
}

void emit(ex1_call *call, void *user, const ex1_value *args, size_t) noexcept
{
    try {
        auto& block = *static_cast<Block *>(user);
        push(block.emitted.get(), string(script_text(args[0])));
        return_nil(call);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

void emit_string(ex1_call *call, void *user, const ex1_value *args, size_t) noexcept
{
    try {
        auto& block = *static_cast<Block *>(user);
        const auto directive = args[1].as.boolean ? ".asciiz " : ".ascii ";
        push(block.emitted.get(), string(directive + assembly_string(script_text(args[0]))));
        return_nil(call);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

void emit_bytes(ex1_call *call, void *user, const ex1_tree *args, size_t) noexcept
{
    try {
        auto& block = *static_cast<Block *>(user);
        if (args[0].count == 0)
            throw std::invalid_argument("ldomil.emit_bytes requires at least one byte");
        std::string line = ".byte ";
        for (size_t i = 0; i < args[0].count; ++i) {
            const auto byte = args[0].items[i].value.as.i64;
            if (byte < -128 || byte > 255)
                throw std::invalid_argument("ldomil.emit_bytes byte is out of range");
            if (i)
                line += ", ";
            line += std::to_string(byte);
        }
        push(block.emitted.get(), string(line));
        const ex1_tree nil{};
        ex1_return_tree(call, &nil);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

void emit_integer(ex1_call *call, void *user, const ex1_value *args, size_t) noexcept
{
    try {
        auto& block = *static_cast<Block *>(user);
        const auto type = script_text(args[0]);
        constexpr struct { std::string_view type; unsigned bits; } widths[] = {
            {"i8", 8}, {"u8", 8}, {"i16", 16}, {"u16", 16},
            {"i32", 32}, {"u32", 32}, {"i64", 64}, {"u64", 64},
        };
        const auto width = std::ranges::find_if(widths, [type](const auto& entry) {
            return entry.type == type;
        });
        if (width == std::end(widths))
            throw std::invalid_argument("ldomil.emit_integer requires an integer width");
        const bool signed_type = type.front() == 'i';
        const auto value = args[1].as.i64;
        const auto limit = width->bits < 64 ? std::int64_t{1} << (width->bits - signed_type) : 0;
        if ((!signed_type && value < 0) ||
            (width->bits < 64 && (value < -limit || value >= limit)))
            throw std::invalid_argument("ldomil.emit_integer value is out of range");
        push(block.emitted.get(), string("." + std::string(type) + " " + std::to_string(value)));
        return_nil(call);
    } catch (const std::exception& error) {
        ex1_fail(call, error.what());
    }
}

// Old CCAMR blocks used the ldomil table. These wrappers preserve its call
// syntax while the interpreter and all native calls go through Extens1bl.
constexpr std::string_view ccamr_prelude = R"(
local ldomil = {}
function ldomil.define(name, value)
  local kind = type(value)
  if kind == "number" then
    kind = math.type(value) == "integer" and "i64" or "f64"
  elseif kind == "boolean" then
    kind = "bool"
  end
  extens1bl("ldomil.define_" .. kind, tostring(name), value)
end
function ldomil.emit(...)
  local arity = select("#", ...)
  if arity == 0 then error("ldomil.emit requires a value") end
  local text = tostring((...))
  for i = 2, arity do
    text = text .. " " .. tostring(select(i, ...))
  end
  extens1bl("ldomil.emit", text)
end
function ldomil.emit_string(value, terminated)
  extens1bl("ldomil.emit_string", tostring(value), terminated == true)
end
function ldomil.emit_bytes(values)
  extens1bl("ldomil.emit_bytes", values)
end
for _, width in ipairs({"i8", "u8", "i16", "u16", "i32", "u32", "i64", "u64"}) do
  ldomil["emit_" .. width] = function(value)
    extens1bl("ldomil.emit_integer", width, value)
  end
end
)";

void register_ldomil(extens1bl::Registry& registry, Block& block)
{
    constexpr struct { const char *name; ex1_type type; } definitions[] = {
        {"ldomil.define_nil", EX1_NIL}, {"ldomil.define_bool", EX1_BOOL},
        {"ldomil.define_i64", EX1_I64}, {"ldomil.define_f64", EX1_F64},
        {"ldomil.define_string", EX1_STRING},
    };
    for (const auto& definition : definitions) {
        const ex1_type parameters[] = {EX1_STRING, definition.type};
        registry.add(ex1_function{definition.name, parameters, 2, EX1_NIL, define, &block});
    }
    constexpr ex1_type text[] = {EX1_STRING};
    constexpr ex1_type text_flag[] = {EX1_STRING, EX1_BOOL};
    constexpr ex1_type width_value[] = {EX1_STRING, EX1_I64};
    registry.add(ex1_function{"ldomil.emit", text, 1, EX1_NIL, emit, &block});
    registry.add(ex1_function{"ldomil.emit_string", text_flag, 2, EX1_NIL, emit_string, &block});
    registry.add(ex1_function{"ldomil.emit_integer", width_value, 2, EX1_NIL, emit_integer, &block});
    registry.add(ex1_tree_function{"ldomil.emit_bytes", "(list<i64>)->nil", emit_bytes, &block});
}

} // namespace

Value metaprogramming(std::string_view kernel, std::string_view operation,
                      const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (kernel != "ilkern.metaprog.script_bridge" && kernel != "ilkern.metaprog.lua_bridge")
        return {};
    auto result = object();
    put(result.get(), "engine", string("extens1bl"));
    if (operation == "describe_bridge") {
        put(result.get(), "source_kernel", string(kernel));
        auto languages = array();
        for (const auto& language : scripting::languages)
            if (ex1_available(language.id))
                push(languages.get(), string(language.name));
        put(result.get(), "languages", std::move(languages));
        auto feeds = array();
        push(feeds.get(), string("ilkern.frontend.directive_import"));
        put(result.get(), "feeds", std::move(feeds));
        return result;
    }

    const auto *source = data(payload);
    const auto engine = text(get(source, "engine"), text(get(options, "engine"), "auto"));
    if (engine != "extens1bl" && engine != "auto" &&
        !(engine == "builtin" && kernel == "ilkern.metaprog.lua_bridge"))
        throw std::invalid_argument("metaprogramming engine must be extens1bl");
    const auto language = text(get(source, "language"), text(get(options, "language"), "ccamr"));
    const auto id = scripting::language(language);
    if (!ex1_available(id))
        throw Unavailable("Extens1bl backend unavailable: " + std::string(language));
    const auto *code = get(source, "code");
    if (!code && source != payload)
        code = get(payload, "code");
    if (!code || code->kind != MLVM_K_STRING)
        throw std::invalid_argument("eval_block requires a code string");
    const auto *captures = get(source, "captures");
    if (captures && captures->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("captures must be an object");

    Block block{captures ? clone(captures) : object()};
    extens1bl::Registry registry;
    register_ldomil(registry, block);
    extens1bl::Session session(registry, id);
    std::string program;
    if (id == EX1_CCAMR && kernel == "ilkern.metaprog.lua_bridge")
        program = ccamr_prelude;
    program += text(code);
    scripting::evaluate(session, program);

    put(result.get(), "language", string(language));
    put(result.get(), "symbols", std::move(block.symbols));
    put(result.get(), "emitted", std::move(block.emitted));
    put(result.get(), "diagnostics", array());
    return result;
}

} // namespace mlvm::ilkern::detail
