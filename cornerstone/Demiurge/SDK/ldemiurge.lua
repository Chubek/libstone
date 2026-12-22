-- Demiurge SDK v1. The host supplies the annotation name and budget.
local M = {version=1, profiles={}, libraries={}, synthesis={}, backends={}}
local libs, methods, targets = {}, {}, {}
local function register(registry, name, value)
    assert(type(name) == "string" and name:match("^[%a_][%w_]*$"), "invalid extension name")
    assert(registry[name] == nil, "duplicate registration: " .. name)
    registry[name] = value
end

function M.quote(x)
    if type(x) == "boolean" or type(x) == "number" then return tostring(x) end
    assert(type(x) == "string", "expected a scalar")
    local s = x:gsub('[%c\\"]', function(c)
        return string.format("\\u%04x", string.byte(c))
    end)
    return '"' .. s .. '"'
end

function M.operator(name, inputs, output, expression)
    return "operator " .. name .. " " .. table.concat(inputs," ") ..
           " -> " .. output .. " " .. M.quote(expression)
end

-- Scalar operators evaluate in a fresh CCAMR state at application runtime.
function M.ccamr(name, inputs, output, expression)
    local scalar = {Text=true, Int=true, Bool=true}
    assert(scalar[output], "expected scalar CCAMR result")
    local args = {}
    for i, t in ipairs(inputs) do
        assert(scalar[t], "expected scalar CCAMR operand")
        table.insert(args, "a" .. (i-1))
    end
    local body = "ccamr_call(" .. M.quote(expression) .. ", " .. M.quote(output) ..
                 ", [" .. table.concat(args,", ") .. "])"
    return M.operator(name,inputs,output,body)
end

function M.libraries.register(name, declarations)
    if type(declarations) == "table" then declarations = table.concat(declarations,"\n") end
    assert(type(declarations) == "string","expected library declarations")
    register(libs, name, declarations)
end

function M.synthesis.register(name, fn)
    assert(type(fn) == "function","expected a synthesis callback")
    register(methods, name, fn)
end

function M.backends.register(name, fn)
    assert(type(fn) == "function","expected a backend callback")
    register(targets, name, fn)
end

local Graph = {}
Graph.__index = Graph
function Graph:line(text)
    assert(type(text) == "string","expected declaration text")
    table.insert(self.lines, text)
    return self
end
function Graph:declare(...)
    return self:line(table.concat({...}," "))
end
function Graph:import(...) return self:declare("import",...) end
function Graph:arg(name,t,help) return self:declare("arg",name,t,M.quote(help or name)) end
function Graph:flag(name,s,l,help)
    return self:declare("flag",name,M.quote(s),M.quote(l),M.quote(help or name))
end
function Graph:option(name,v,help)
    return self:declare("option",name,M.quote(v),M.quote(help or name))
end
function Graph:field(name,v,help)
    return self:declare("field",name,M.quote(v),M.quote(help or name))
end
function Graph:const(name,v) return self:declare("const",name,M.quote(v)) end
function Graph:let(...) return self:declare("let",...) end
function Graph:synthesize(...) return self:declare("synth",...) end
function Graph:emit(...) return self:declare("emit",...) end
function Graph:source() return table.concat(self.lines,"\n") end
function M.fragment() return setmetatable({lines={}},Graph) end
function M.profiles.create(...)
    local g = M.fragment()
    if select("#",...) > 0 then g:declare("use",...) end
    return g
end

-- The host uses a string-only JSON manifest. Callback closures stay in CCAMR.
local function manifest(registry)
    local result = {}
    for k,v in pairs(registry) do
        table.insert(result,M.quote(k)..":"..M.quote(type(v)=="string" and v or "callback"))
    end
    return "{"..table.concat(result,",").."}"
end
function M._invoke(action, key, payload, graph)
    if action == "prepare" then
        local src = ""
        if key ~= "" then
            assert(getmetatable(graph)==Graph,"specification must return a profile graph")
            src = "program "..key.."\n"..graph:source()
        end
        return '{"source":'..M.quote(src)..',"libraries":'..manifest(libs)..
            ',"synthesis":'..manifest(methods)..',"backends":'..manifest(targets)..'}'
    end
    local callbacks = action == "synthesis" and methods or targets
    local fn = assert(callbacks[key],"unknown extension: "..key)
    local result = fn(payload)
    if action == "synthesis" and getmetatable(result)==Graph then result=result:source() end
    assert(type(result)=="string","callback must return text")
    return result
end
return M
