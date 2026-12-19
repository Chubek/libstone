-- An analysis pass for the three message contracts. A port must have
-- been declared before a send or receive. Child lists are one-based in Lua.
local slots = {}
for i = 0, lshiba30.atx_count() - 1 do
    local rule = lshiba30.atx(i)
    slots[rule.label] = rule.slot
end
assert(slots.port == "declaration" and slots.send == "statement" and
       slots.receive == "primary", "register all three message contracts")

local ports = {}
local function visit(id)
    local n = lshiba30.node(id)
    if n.kind == "port" then
        local name = lshiba30.node(n.children[2]).text
        assert(not ports[name], "duplicate port " .. name)
        ports[name] = true
    elseif n.kind == "send" or n.kind == "receive" then
        local index = n.kind == "send" and 2 or 3
        local name = lshiba30.node(n.children[index]).text
        assert(ports[name], "unknown port " .. name)
    end
    for i = 1, #n.children do visit(n.children[i]) end
end
visit(lshiba30.root())
