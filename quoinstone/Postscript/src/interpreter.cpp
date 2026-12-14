#include <postscript/interpreter.hpp>
#include <ccamr/ccamr.hpp>
#include <stdexcept>
#include <limits>

namespace quoinstone::postscript {
namespace {
#include "modules.inc"

std::string command_name(const char* source) {
    const auto chunk = ccamr::parse(source);
    const ccamr::Directive* command = nullptr;
    unsigned stacks = 0;
    for (const auto& d : chunk.directives) {
        if (d.name == "PSCommand") {
            if (command || d.target != "apply" || !d.value || d.value->empty())
                throw std::runtime_error("invalid PSCommand");
            command = &d;
        } else if (d.name == "PSStack") {
            if (!d.value || d.value->find("->") == std::string::npos)
                throw std::runtime_error("invalid PSStack");
            ++stacks;
        }
    }
    for (const auto& stmt : chunk.body.statements) {
        const auto* fn = stmt->get<ccamr::LocalFunctionStmt>();
        if (!fn || fn->name != "apply") continue;
        unsigned attached = 0;
        bool found = false;
        for (auto* d : ccamr::directives_for_statement(chunk, *stmt)) {
            if (d == command) found = true;
            if (d->name == "PSStack") ++attached;
        }
        if (found && stacks && attached == stacks) return *command->value;
    }
    throw std::runtime_error("expected command and stack directives on local function apply");
}

std::string bootstrap() {
    std::string code = "local new = (function()\n";
    code += runtime;
    code += "\nend)()\nlocal vm = new(ps_limit)\n";
    for (auto* source : modules) {
        code += "vm.register(\"";
        for (unsigned char c : command_name(source))
            code += "\\" + std::to_string(static_cast<unsigned>(c));
        code += "\", (function()\n";
        code += source;
        code += "\nend)())\n";
    }
    code += R"PS(
local i = 1
while i <= #ps_input do
  local b = string.byte(ps_input, i)
  if b == 37 then
    repeat
      i = i + 1
      b = string.byte(ps_input, i)
    until not b or b == 10 or b == 13
  elseif b <= 32 then
    i = i + 1
  else
    local start = i
    repeat
      i = i + 1
      b = string.byte(ps_input, i)
    until not b or b <= 32 or b == 37
    local ok, err = vm.execute(string.sub(ps_input, start, i - 1))
    if not ok then
      return tostring(start - 1) .. ":" .. err .. ":" .. vm.render()
    end
  end
end
return "0::" .. vm.render()
)PS";
    return code;
}
} // namespace

Result evaluate(std::string_view source, std::size_t stack_limit) {
    static const std::string driver = bootstrap();
    ccamr::StateOptions options;
    options.limits.instructions = 1000000;
    if (source.size() > options.limits.source_bytes ||
        stack_limit > std::numeric_limits<std::int64_t>::max())
        return {"", "limitcheck", 0};
    ccamr::State state(options);
    if (!state.set_global("ps_input", source) || !state.set_global("ps_limit", stack_limit))
        throw std::runtime_error("unable to initialize PostScript state");
    const auto value = ccamr::run(state, driver);
    const auto* text = value.as_string();
    if (!text) throw std::runtime_error("invalid PostScript driver response");
    const auto a = text->find(':');
    const auto b = text->find(':', a + 1);
    if (a == std::string::npos || b == std::string::npos)
        throw std::runtime_error("malformed PostScript driver response");
    return {text->substr(b+1), text->substr(a+1,b-a-1), std::stoull(text->substr(0,a))};
}
} // namespace quoinstone::postscript
