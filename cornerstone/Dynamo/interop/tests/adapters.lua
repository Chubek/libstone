-- Run from the Dynamo directory: lua interop/tests/adapters.lua interop/adapters/*.lua
-- CCAMR directives are not Lua syntax; remove only directive lines for this
-- isolated sketch smoke test. This does not exercise CCAMR or a real Pebble.
assert(#arg > 0, "pass adapter paths")
for _, path in ipairs(arg) do
    local file = assert(io.open(path, "r"))
    local source = file:read("*a")
    file:close()
    source = source:gsub("{![^\n]*}\n", "")
    local env = setmetatable({adapter = {pebble = "wrong", facet = "wrong"}},
                             {__index = _G})
    local sketch = assert(load(source, "@" .. path, "t", env))()
    local input = {}
    assert(sketch.ingest(input) == input, path)
    local result = sketch.dispatch({}, input)
    assert(result.status == "planned", path)
    assert(result.pebble == sketch.pebble and result.facet == sketch.facet, path)
    assert(sketch.emit(result) == result, path)
end
print(("passed %d adapter sketches"):format(#arg))
