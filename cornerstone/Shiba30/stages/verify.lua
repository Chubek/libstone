-- Native validation already checks tree reachability, node spans against the
-- source, and registered contracts. Check C23 AST layout and selected shapes.
local arities = {
    group = {1, 1},
    unary = {1, 1},
    postfix = {1, 1},
    binary = {2, 2},
    assignment = {2, 2},
    conditional = {3, 3},
    call = {1},
    subscript = {2, 2},
    access = {2, 2},
    cast = {2, 2},
    ["compound-literal"] = {2, 2},
    ["string-literal"] = {1},
    ["for-init"] = {0, 1},
    ["for-test"] = {0, 1},
    ["for"] = {3, 4},
    ["if"] = {2, 3},
    ["while"] = {2, 2},
    ["do"] = {2, 2},
    switch = {2, 2},
    ["return"] = {0, 1},
    ["goto"] = {1, 1},
    ["break"] = {0, 0},
    continue = {0, 0},
}
local child_kinds = {
    access = { [2] = "name" },
    cast = { "type" },
    ["compound-literal"] = { "type", "initializer" },
    ["for"] = { [2] = "for-test" },
    ["goto"] = { "name" },
}

local function invalid(id, node, reason)
    error("C23 AST verification: node " .. id .. " (" .. node.kind ..
          ", byte " .. node.begin .. "): " .. reason)
end

local root_id = lshiba30.root()
assert(root_id ~= nil, "C23 AST verification: missing root")
local root = lshiba30.node(root_id)
if root.kind ~= "translation-unit" or root.begin ~= 0 then
    invalid(root_id, root, "expected translation-unit root starting at byte zero")
end

local stack = {{id = root_id, node = root}}
while #stack > 0 do
    local entry = stack[#stack]
    stack[#stack] = nil
    local id = entry.id
    local node = entry.node
    local kind = node.kind
    local count = #node.children
    local arity = arities[kind]
    if arity and (count < arity[1] or (arity[2] and count > arity[2])) then
        invalid(id, node, "unexpected child count " .. count)
    end
    if kind == "for-test" and node.text ~= "" and (node.text ~= "1" or count ~= 0) then
        invalid(id, node, "expected an empty spelling or an elaborated test of 1")
    end

    local roles = child_kinds[kind]
    local offset = node.begin
    for index = 1, count do
        local child_id = node.children[index]
        local child = lshiba30.node(child_id)
        if not child or child.begin < offset or child["end"] > node["end"] then
            invalid(id, node, "out-of-order or out-of-range child " .. child_id)
        end
        local expected = roles and roles[index]
        if kind == "string-literal" then
            expected = "string"
        end
        if expected and child.kind ~= expected then
            invalid(id, node, "child " .. index .. " must be " .. expected)
        end
        offset = child["end"]
        stack[#stack + 1] = {id = child_id, node = child}
    end
end
