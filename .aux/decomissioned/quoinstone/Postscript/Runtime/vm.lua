local function new(limit)
  local vm = {
    stack = {}, limit = limit, null = {}, mark = {},
    execution = {}, dictionaries = {}, graphics = {}, commands = {}
  }

  function vm.register(name, op)
    assert(type(op) == "table" and op.name == name and type(op.apply) == "function",
           "invalid command module")
    assert(vm.commands[name] == nil, "duplicate command")
    vm.commands[name] = op
  end

  function vm.execute(token)
    local value
    if token == "false" then value = false
    elseif token == "true" then value = true
    elseif token == "null" then value = vm.null
    elseif token == "mark" then value = vm.mark
    else value = tonumber(token) end
    if value ~= nil then
      if #vm.stack >= limit then return nil, "stackoverflow" end
      vm.stack[#vm.stack + 1] = value
      return true
    end
    local op = vm.commands[token]
    if not op then return nil, "undefined" end
    return op.apply(vm)
  end

  function vm.render()
    local items = {}
    for i = 1, #vm.stack do
      local x = vm.stack[i]
      if x == vm.null then items[i] = "null"
      elseif x == vm.mark then items[i] = "mark"
      else items[i] = tostring(x) end
    end
    return table.concat(items, " ")
  end
  return vm
end
return new
