-- C23 supplies a nonzero constant when expression-2 of a for loop is omitted.
-- Keep the slot (and its semicolon span) so it still occupies the same AST role.
for id = 0, lshiba30.count() - 1 do
    local node = lshiba30.node(id)
    if node.kind == "for-test" and node.text == "" and #node.children == 0 then
        lshiba30.rewrite(id, "for-test", "1")
    end
end
