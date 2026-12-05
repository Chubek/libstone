-- CCAMR Lua authoring library. Its outputs are ordinary Aurocks grammar and C99.
local laurocks = {}

function laurocks.gprintf(format, ...)
    return string.format(format, ...)
end

local function text(value, what)
    assert(type(value) == "string" and not value:find("\0", 1, true),
        what .. " must be a string without NUL bytes")
    return value
end

local function line(value, what)
    assert(not text(value, what):find("[\r\n]"), what .. " must fit on one line")
    return value
end

local function name(value, what)
    assert(type(value) == "string" and value:match("^[A-Za-z_][A-Za-z0-9_]*$"),
        what .. " must be an identifier")
    return value
end

function laurocks.literal(value)
    line(value, "literal")
    assert(#value > 0, "use an empty right-hand side instead of an empty literal")
    return '"' .. (value:gsub('[\\"]', '\\%0')) .. '"'
end

-- Aurocks ERE body, with delimiter escapes already written as in .g files.
function laurocks.regex(value)
    line(value, "regular expression")
    assert(#value > 0, "regular expression must be nonempty")
    return "/" .. value .. "/"
end

local function add(out, value)
    out[#out + 1] = value
end

function laurocks.grammar(spec)
    local out = {}
    if spec.prologue ~= nil then
        add(out, laurocks.gprintf("%%{\n%s\n%%}\n", text(spec.prologue, "prologue")))
    end
    add(out, laurocks.gprintf("%%start %s\n", name(spec.start, "start rule")))
    if spec.skip ~= nil then
        add(out, laurocks.gprintf("%%skip %s\n", laurocks.regex(spec.skip)))
    end
    for _, directive in ipairs(spec.directives or {}) do
        add(out, line(directive, "grammar directive") .. "\n")
    end
    assert(type(spec.rules) == "table" and #spec.rules > 0, "grammar needs at least one production")
    for _, rule in ipairs(spec.rules) do
        local rhs = rule.rhs
        assert(type(rhs) == "table", "production needs a right-hand side array")
        for _, symbol in ipairs(rhs) do
            line(symbol, "grammar symbol")
        end
        local symbols = #rhs == 0 and "%empty" or table.concat(rhs, " ")
        add(out, laurocks.gprintf("%s: %s", name(rule.lhs, "rule name"), symbols))
        for _, directive in ipairs(rule.directives or {}) do
            add(out, " " .. line(directive, "production directive"))
        end
        if rule.action ~= nil then
            add(out, laurocks.gprintf(" {\n%s\n}", text(rule.action, "action")))
        end
        add(out, ";\n")
    end
    if spec.epilogue ~= nil then
        add(out, laurocks.gprintf("%%%%\n%s\n", text(spec.epilogue, "epilogue")))
    end
    return table.concat(out)
end

function laurocks.c_string(value)
    text(value, "C string")
    return '"' .. (value:gsub(".", function(char)
        local byte = char:byte()
        -- Octal escapes also avoid C99 trigraphs and hexadecimal escape merging.
        if byte < 32 or byte > 126 or char == '"' or char == "\\" or char == "?" then
            return laurocks.gprintf("\\%03o", byte)
        end
        return char
    end)) .. '"'
end

function laurocks.diagnostics(spec)
    local entry = name(spec.entrypoint or "yyparse", "parser entry point")
    local fn = name(spec.name, "diagnostic function")
    assert(fn ~= entry and fn ~= entry .. "_error", "diagnostic function shadows a parser symbol")
    local out = {
        "#include <string.h>\n\n",
        laurocks.gprintf("const char *%s_error(void);\n\n", entry),
        laurocks.gprintf("const char *%s(void) {\n", fn),
        laurocks.gprintf("    const char *at = %s_error();\n", entry),
        "    if (!at) return NULL;\n",
    }
    for _, case in ipairs(spec.cases or {}) do
        assert((case.eof == true) ~= (case.prefix ~= nil), "diagnostic case needs eof or prefix")
        local message = laurocks.c_string(case.message)
        if case.eof then
            add(out, laurocks.gprintf("    if (!*at) return %s;\n", message))
        else
            local prefix = laurocks.c_string(case.prefix)
            assert(#case.prefix > 0, "diagnostic prefix must be nonempty")
            add(out, laurocks.gprintf("    if (strncmp(at, %s, %d) == 0) return %s;\n",
                prefix, #case.prefix, message))
        end
    end
    add(out, laurocks.gprintf("    return %s;\n}\n",
        laurocks.c_string(spec.fallback or "unexpected input")))
    return table.concat(out)
end

-- Profiles are Lua chunks returning a table of text artifacts. `sink#name`
-- selects an artifact by table key; an unqualified `sink` selects `code`.
function laurocks.plan(source, filename)
    local directives = meta.directives(source)
    local chunk = assert(load(source, filename, "t"))
    local artifacts = chunk(laurocks)
    assert(type(artifacts) == "table", "profile must return an artifact table")
    local plan, paths, targets = {}, {}, {}
    for _, directive in ipairs(directives) do
        if directive.name == "sink" then
            local path = directive.value
            local target = directive.target ~= "" and directive.target or "code"
            assert(path and path:match("^[A-Za-z0-9_][A-Za-z0-9_.-]*$"),
                "sink requires a quoted output basename")
            assert(not paths[path], "duplicate sink path: " .. path)
            assert(not targets[target], "duplicate sink target: " .. target)
            paths[path], targets[target] = true, true
            add(plan, {path = path, content = text(artifacts[target], "artifact " .. target)})
        end
    end
    assert(#plan > 0, "profile needs at least one sink directive")
    for target in pairs(artifacts) do
        assert(targets[target], "artifact has no sink: " .. tostring(target))
    end
    return plan
end

return laurocks
