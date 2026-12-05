local precedence = {["+"]=1, ["-"]=1, ["*"]=2, ["/"]=2, ["%"]=2}
local operations = {
  ["+"]=function(a,b) return a+b end,
  ["-"]=function(a,b) return a-b end,
  ["*"]=function(a,b) return a*b end,
  ["/"]=function(a,b) assert(b~=0,"division by zero"); return a/b end,
  ["%"]=function(a,b) assert(b~=0,"division by zero"); return a%b end
}

local function evaluate(source, notation)
  local tokens={}
  local pos=1
  while pos<=#source do
    local rest=source:sub(pos)
    local space=rest:match("^%s+")
    if space then pos=pos+#space
    else
      local number
      if notation=="polish" then number=rest:match("^%-?%d+%.?%d*") end
      number=number or rest:match("^%d+%.?%d*")
      local token=number or rest:sub(1,1)
      assert(number or precedence[token] or token=="(" or token==")","unexpected expression token "..token)
      tokens[#tokens+1]=number and tonumber(number) or token
      assert(#tokens<=512,"expression token limit exceeded")
      pos=pos+#token
    end
  end
  local index=1
  local function take()
    local value=tokens[index]
    assert(value~=nil,"incomplete expression")
    index=index+1
    return value
  end
  local function closing() assert(take()==")","expected closing parenthesis") end
  local function infix(min)
    local token=take()
    local value
    if type(token)=="number" then value=token
    elseif token=="(" then value=infix(1); closing()
    elseif token=="-" then value=-infix(3)
    elseif token=="+" then value=infix(3)
    else error("expected number, sign, or parenthesis") end
    while (precedence[tokens[index]] or 0)>=min do
      local op=take()
      value=operations[op](value,infix(precedence[op]+1))
    end
    return value
  end
  local function polish()
    local token=take()
    if type(token)=="number" then return token end
    if token=="(" then local value=polish(); closing(); return value end
    local op=assert(operations[token],"expected Polish operator")
    local left=polish()
    return op(left,polish())
  end
  local value
  if notation=="infix" then value=infix(1)
  elseif notation=="polish" then value=polish()
  else error("unknown expression notation "..notation) end
  assert(index>#tokens,"trailing expression input")
  return value
end

return {forms={Eval=true}, options={Eval={notation="string"}},
        lower=function(f)
          local result=evaluate(f.raw, f.a.notation or "infix")
          return function() return result end
        end}
