-- Build Typus source; the Typus checker remains responsible for semantics.
local M = {}

local function fail(message)
    error("typus.lua: " .. message, 3)
end

local function name(value)
    if type(value) ~= "string" or not value:match("^[A-Za-z_][A-Za-z0-9_]*$") or value == "_" then
        fail("expected an identifier")
    end
    return value
end

local function text(value)
    if type(value) ~= "string" or value == "" or value:find("[\r\n]") then
        fail("expected a nonempty single-line Typus expression")
    end
    return value
end

local function array(value)
    if type(value) ~= "table" or getmetatable(value) ~= nil then
        fail("expected a plain array")
    end
    local n, count = #value, 0
    for k in pairs(value) do
        if type(k) ~= "number" or k % 1 ~= 0 or k < 1 or k > n then
            fail("expected a dense array")
        end
        count = count + 1
    end
    if count ~= n then fail("expected a dense array") end
    return n
end

local function params(value)
    if value == nil then return "" end
    array(value)
    local result = {}
    for i, p in ipairs(value) do
        if type(p) ~= "table" then fail("expected a parameter pair") end
        if array(p) ~= 2 then fail("expected a parameter pair") end
        result[i] = name(p[1]) .. " : " .. text(p[2])
    end
    return #result == 0 and "" or "(" .. table.concat(result, ", ") .. ")"
end

local function fields(value)
    array(value)
    local result = {}
    for i, field in ipairs(value) do
        if type(field) ~= "table" or array(field) ~= 2 then fail("expected a field pair") end
        result[i] = name(field[1]) .. " : " .. text(field[2])
    end
    return table.concat(result, " ")
end

local Book = {}
Book.__index = Book

function M.book(module)
    return setmetatable({lines = {"module " .. name(module)}}, Book)
end

function Book:primitive(id, sort, parameters)
    self.lines[#self.lines + 1] = "primitive " .. name(id) .. params(parameters) .. " : " .. text(sort or "Type")
    return self
end

function Book:opaque(id, sort, parameters)
    self.lines[#self.lines + 1] = "opaque " .. name(id) .. params(parameters) .. " : " .. text(sort or "Type")
    return self
end

function Book:alias(id, expression, parameters)
    self.lines[#self.lines + 1] = "alias " .. name(id) .. params(parameters) .. " = " .. text(expression)
    return self
end

function Book:newtype(id, expression)
    self.lines[#self.lines + 1] = "newtype " .. name(id) .. " = " .. text(expression)
    return self
end

function Book:record(id, members, parameters)
    self.lines[#self.lines + 1] = "record " .. name(id) .. params(parameters) .. " { " .. fields(members) .. " }"
    return self
end

function Book:variant(id, constructors, parameters)
    array(constructors)
    local result = {}
    for i, constructor in ipairs(constructors) do
        if type(constructor) ~= "table" or array(constructor) ~= 2 then
            fail("expected a constructor pair")
        end
        local args = constructor[2]
        array(args)
        local rendered = {}
        for j, arg in ipairs(args) do rendered[j] = text(arg) end
        result[i] = name(constructor[1]) .. (#rendered > 0 and "(" .. table.concat(rendered, ", ") .. ")" or "")
    end
    self.lines[#self.lines + 1] = "variant " .. name(id) .. params(parameters) .. " { " .. table.concat(result, " ") .. " }"
    return self
end

function Book:source()
    return table.concat(self.lines, "\n") .. "\n"
end

return M
