LIB = asdl.lib.new "std.frontend_syntax"

local I = asdl.lib.require("std.ir")

function LIB.Preprocess(source, defines)
    local stack, lines, active = {}, {}, true
    for line in (source.."\n"):gmatch("([^\n]*)\n") do
        local directive, key = line:match("^%s*#(%w+)%s*(%w*)%s*$")
        if directive == "if" and key ~= "" then
            stack[#stack+1] = {parent=active}
            active = active and not not (defines or {})[key]
        elseif directive == "else" and key == "" then
            local frame = assert(stack[#stack], "unexpected #else")
            assert(not frame.other, "duplicate #else")
            frame.other, active = true, frame.parent and not active
        elseif directive == "end" and key == "" then
            active = assert(stack[#stack], "unexpected #end").parent
            stack[#stack] = nil
        elseif directive then
            error("invalid directive at line "..(#lines+1))
        end
        lines[#lines+1] = active and not directive and line or ""
    end
    assert(#stack == 0, "missing #end")
    return table.concat(lines, "\n")
end

function LIB.Lex(source)
    local tokens, row = {source=source}, 0
    for line in (source.."\n"):gmatch("([^\n]*)\n") do
        row = row+1
        local pos = 1
        while pos <= #line do
            local rest = line:sub(pos)
            if rest:sub(1,2) == "--" then break end
            local word = rest:match("^%s+") or rest:match("^[%a_][%w_]*")
                or rest:match("^%d+") or rest:match("^%->") or rest:match("^==")
                or rest:match("^[+*/=(),@<%-]")
            assert(word, "unexpected character at "..row..":"..pos)
            if not word:match("^%s") then
                tokens[#tokens+1] = {text=word,line=row,column=pos}
            end
            pos = pos+#word
        end
    end
    tokens[#tokens+1] = {text="<eof>",line=row+1,column=1}
    return tokens
end

-- A line of bindings followed by a peer expression implies 'in'.
function LIB.Layout(tokens)
    local out, depth, previous = {source=tokens.source}, 0
    for _,t in ipairs(tokens) do
        if previous and t.line ~= previous.line and depth == 0 and
            t.column == 1 and t.text ~= "in" and t.text ~= "<eof>" then
            out[#out+1] = {text="in",line=t.line,column=1,implicit=true}
        end
        if t.text == "(" then depth = depth+1 end
        if t.text == ")" then depth = depth-1 end
        out[#out+1], previous = t,t
    end
    return out
end

local precedence = {["=="]=1,["<"]=1,["+"]=2,["-"]=2,["*"]=3,["/"]=3}
local reserved = {["let"]=true,["in"]=true,["if"]=true,["then"]=true,
    ["else"]=true,fn=true,["true"]=true,["false"]=true}

function LIB.Parse(tokens)
    local p, expr = 1
    local function peek() return tokens[p].text end
    local function take(expected)
        local t = tokens[p]
        assert(t.text ~= "<eof>" and (not expected or t.text == expected),
            "expected "..(expected or "expression").." at "..t.line..":"..t.column)
        p = p+1
        return t.text
    end
    local function name()
        local n = take()
        assert(n:match("^[%a_]") and not reserved[n], "invalid name "..n)
        return n
    end
    expr = function(min)
        local start, w, x = p, peek()
        if w == "let" or w == "fn" then
            take()
            x = {tag=w,params={}}
            if w == "let" then x.name = name() end
            local sep = w == "let" and "=" or "->"
            while peek() ~= sep do x.params[#x.params+1] = name() end
            take(sep)
            if w == "let" then
                x.value = expr()
                take("in")
            else
                assert(#x.params > 0, "empty fn")
            end
            x.body = expr()
        elseif w == "if" then
            take()
            local c = expr()
            take("then")
            local y = expr()
            take("else")
            x = I.If(c,y,expr())
        elseif w == "(" then
            take()
            x = {tag="group",inner=expr()}
            take(")")
        elseif w == "true" or w == "false" then x = I.Const(take()=="true")
        elseif w:match("^%d") then x = I.Const(assert(math.tointeger(tonumber(take()))))
        elseif w == "@" then
            take()
            x = {tag="macro",name=name()}
            take("(")
            x.arg = expr()
            take(")")
        else x = I.Var(name()) end
        while true do
            local op = peek()
            if op == "(" then
                take()
                local args = {expr()}
                while peek() == "," do take() args[#args+1] = expr() end
                take(")")
                x = {tag="call",fn=x,args=args}
            elseif precedence[op] and precedence[op] >= (min or 1) then
                take()
                x = I.Prim(op,{x,expr(precedence[op]+1)})
            else break end
        end
        x.first,x.last = start,p-1
        return x
    end
    local root = expr()
    assert(peek()=="<eof>", "trailing token "..peek().." at line "..tokens[p].line)
    return {source=tokens.source,tokens=tokens,root=root}
end

local function walk(x,post)
    local y = {}
    for k,v in pairs(x) do
        if k == "args" then
            y.args = {}
            for i,a in ipairs(v) do y.args[i] = walk(a,post) end
        elseif type(v)=="table" and v.tag then y[k] = walk(v,post)
        else y[k] = v end
    end
    return post(y)
end

function LIB.Abstract(cst)
    return walk(cst.root,function(x)
        x.first,x.last = nil,nil
        if x.tag=="group" then return x.inner end
        return x
    end)
end

function LIB.Disambiguate(tree,select)
    return walk(tree,function(x)
        if x.tag=="choice" then
            return assert(x.args[select(x.args)],"unresolved ambiguity")
        end
        return x
    end)
end

function LIB.Desugar(tree,options)
    return walk(tree,function(x)
        if x.tag=="call" then
            local f = x.fn
            local primitive = f.tag=="var" and ((options or {}).intrinsics or {})[f.name]
            if primitive then return I.Prim(primitive,x.args) end
            for _,a in ipairs(x.args) do f = I.App(f,a) end
            return f
        elseif x.params then
            local v = x.value or x.body
            for i=#x.params,1,-1 do v = I.Lambda(x.params[i],v) end
            if x.tag=="fn" then return v end
            return I.Let(x.name,v,x.body)
        end
        return x
    end)
end

function LIB.Expand(tree,macros)
    return walk(tree,function(x)
        if x.tag~="macro" then return x end
        local m = assert(macros[x.name],"unknown macro "..x.name)
        for n in pairs(I.Free(m.body)) do
            assert(n==m.param,"free identifier in macro "..n)
        end
        return I.Substitute(m.body,m.param,x.arg)
    end)
end

asdl.signlib(LIB)
return LIB
