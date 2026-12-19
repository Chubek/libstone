-- Emit a syntax IR with named operand and statement roles, in postorder.
local ops = {
    ["translation-unit"] = "unit",
    compound = "block",
    ["function"] = "function-syntax",
    declaration = "declaration-syntax",
    typedef = "typedef-syntax",
    binding = "declarator-binding",
    ["expression-statement"] = "statement.expression",
    identifier = "expr.name",
    number = "literal.number",
    character = "literal.character",
    constant = "literal.constant",
    ["string-literal"] = "literal.string-sequence",
    string = "literal.string-token",
    unary = "expr.prefix",
    postfix = "expr.postfix",
    binary = "expr.binary",
    assignment = "expr.assign",
    conditional = "expr.select",
    call = "expr.call",
    subscript = "expr.subscript",
    access = "expr.member",
    cast = "expr.cast",
    ["compound-literal"] = "expr.compound-literal",
    generic = "expr.generic",
    ["if"] = "statement.if",
    ["while"] = "statement.while",
    ["do"] = "statement.do",
    ["for"] = "statement.for",
    switch = "statement.switch",
    ["return"] = "statement.return",
    ["goto"] = "statement.goto",
    ["break"] = "statement.break",
    continue = "statement.continue",
}

local roles = {
    unary = {"operand"},
    postfix = {"operand"},
    binary = {"left", "right"},
    assignment = {"target", "value"},
    conditional = {"condition", "then", "else"},
    subscript = {"base", "index"},
    access = {"base", "member"},
    cast = {"type", "operand"},
    ["compound-literal"] = {"type", "initializer"},
    association = {"selector", "value"},
    ["if"] = {"condition", "then", "else"},
    ["while"] = {"condition", "body"},
    ["do"] = {"body", "condition"},
    switch = {"selector", "body"},
    ["return"] = {"value"},
    ["goto"] = {"label"},
    ["expression-statement"] = {"expression"},
    ["for-init"] = {"expression"},
}
local indexed_roles = {
    ["translation-unit"] = "external.",
    compound = "item.",
    ["string-literal"] = "token.",
    initializer = "item.",
}

local function relation(kind, index, count)
    if kind == "for" then
        if index == 1 then return "init" end
        if index == 2 then return "test" end
        if index == count then return "body" end
        return "step"
    end
    if kind == "call" then
        if index == 1 then return "callee" end
        return "argument." .. (index - 1)
    end
    if kind == "generic" then
        if index == 1 then return "controlling-expression" end
        return "association." .. (index - 1)
    end
    if kind == "function" and index == count then
        return "body"
    end
    local fixed = roles[kind]
    if fixed and fixed[index] then
        return fixed[index]
    end
    return (indexed_roles[kind] or "child.") .. index
end

local root = lshiba30.root()
assert(root ~= nil, "C23 syntax lowering: missing root")
lshiba30.clear_ir()

-- Use an explicit stack: a left-associated expression can have a much deeper
-- tree than the amount of recursion the parser used to build it.
local stack = {{id = root, node = lshiba30.node(root), next_child = 1}}
local lowered = {}
while #stack > 0 do
    local entry = stack[#stack]
    local node = entry.node
    local children = node.children
    local child = children[entry.next_child]
    if child ~= nil then
        entry.next_child = entry.next_child + 1
        stack[#stack + 1] = {id = child, node = lshiba30.node(child), next_child = 1}
    else
        local kind = node.kind
        local count = #children
        if (kind == "group" or kind == "for-test") and count == 1 then
            -- The tree already encodes expression grouping, and the for's
            -- test edge already identifies that expression's statement role.
            lowered[entry.id] = lowered[children[1]]
        else
            local op = ops[kind] or ("syntax." .. kind)
            if kind == "for-test" and count == 0 then
                op = "test.omitted"
                if node.text == "1" then
                    op = "literal.number"
                end
            end
            local instruction = lshiba30.emit(op, node.text, entry.id)
            lowered[entry.id] = instruction
            for index = 1, count do
                lshiba30.connect(instruction, lowered[children[index]], relation(kind, index, count))
            end
        end
        stack[#stack] = nil
    end
end
