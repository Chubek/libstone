{!sink#grammar:"commands.g"}
{!sink:"foobar.i"}

local laurocks = ...
local literal = laurocks.literal
local commands = {"quit", "restart"}
local rules = {}
for index, command in ipairs(commands) do
    rules[index] = {
        lhs = "command",
        rhs = {literal(command), literal(";")},
        action = laurocks.gprintf("$$ = (void *) %s;", laurocks.c_string(command)),
    }
end

return {
    grammar = laurocks.grammar {
        start = "command",
        skip = "[[:space:]]+",
        rules = rules,
    },
    code = laurocks.diagnostics {
        name = "command_diagnostic",
        cases = {
            {eof = true, message = "incomplete command; expected a name followed by ';'"},
            {prefix = ",", message = "use ';' instead of ','"},
        },
        fallback = "expected 'quit;' or 'restart;'",
    },
}
