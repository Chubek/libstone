-- PLRM §3.7.3: take snapshots of shared local VM storage, then restore it
-- in place. Views made after a save may still refer to older storage.
local function install(vm)
  local graphics, streams, resources = vm.graphics, vm.streams, vm.font_resources
  local saves, files, generation = {}, {}, 0
  local active_stacks = {}
  local storage = setmetatable({}, {__mode = "k"})
  local function track(object)
    storage[object.data] = {object = object, birth = generation}
    return object
  end

  track(vm.userdict)
  local composite_new = vm.composite_new
  function vm.composite_new(kind, length)
    return track(composite_new(kind, length))
  end

  local open = streams.open
  function streams.open(...)
    local file, err = open(...)
    if file then
      -- open constructs the final backing table after calling composite_new.
      track(file)
      if #saves > 0 and not file.global then files[#files + 1] = file end
    end
    return file, err
  end

  -- Graphics and font callbacks can execute PostScript with a scratch operand
  -- stack. Its caller's operands remain live until the callback returns.
  local run, reset_execution = vm.run, vm.reset_execution
  function vm.run(...)
    local index = #active_stacks + 1
    active_stacks[index] = vm.stack
    local ok, err = run(...)
    active_stacks[index] = nil
    return ok, err
  end
  function vm.reset_execution()
    active_stacks = {}
    reset_execution()
  end

  local function snapshot_storage()
    local snapshot = {}
    for data, allocation in pairs(storage) do
      local object = allocation.object
      local kind = vm.composite_kind(object)
      -- String bytes and file position/I/O are not reverted.
      if not object.global and kind ~= "string" and kind ~= "file" and kind ~= "save" then
        local contents = {}
        local fixed_length
        if kind == "array" or kind == "packedarray" then
          fixed_length = object.length
          table.move(data, 1, fixed_length, 1, contents)
        else
          for key, value in pairs(data) do contents[key] = value end
        end
        snapshot[#snapshot + 1] = {data = data, contents = contents, object = object,
          fixed_length = fixed_length, length = object.length, capacity = object.capacity}
      end
    end
    return snapshot
  end

  local service = {}
  function service.capture()
    -- Appendix B specifies a save nesting limit of at least 15.
    if #saves >= 15 or #graphics.saved >= graphics.limit then return nil, "limitcheck" end
    local snapshot = snapshot_storage()
    local state = graphics.snapshot(false)
    local resource_token = resources.checkpoint()
    generation = generation + 1
    local token = vm.composite_new("save", 0)
    token.global = false
    local frame = {kind = "save", state = state}
    graphics.saved[#graphics.saved + 1] = frame
    graphics.current.clip_stack = {}
    saves[#saves + 1] = {token = token.data, generation = generation, storage = snapshot,
      graphics = frame, packing = vm.packing, global = vm.currentglobal,
      object_format = vm.object_format, resources = resource_token, file_count = #files}
    return token
  end

  local function is_new(object, target)
    local kind = vm.composite_kind(object)
    if not kind or object.global then return false end
    local allocation = storage[object.data]
    if not allocation then return false end
    -- Copies of the target save operand may stay on a stack. Younger saves
    -- may not, regardless of whether they have already been restored.
    if kind == "save" then return allocation.birth > target.generation end
    return allocation.birth >= target.generation
  end

  local function has_newer_objects(target)
    for i = target.file_count + 1, #files do
      if files[i].data.busy then return true end
    end
    for i = 1, #vm.stack - 1 do
      if is_new(vm.stack[i], target) then return true end
    end
    for _, stack in ipairs(active_stacks) do
      if stack ~= vm.stack then
        for i = 1, #stack do
          if is_new(stack[i], target) then return true end
        end
      end
    end
    for i = 1, #vm.dictionaries do
      if is_new(vm.dictionaries[i], target) then return true end
    end
    for i = 1, #vm.execution do
      local frame = vm.execution[i]
      if is_new(frame.value, target) or is_new(frame.proc, target) or
         is_new(frame.object, target) then return true end
      if frame.procedures then
        for _, proc in pairs(frame.procedures) do
          if is_new(proc, target) then return true end
        end
      end
    end
    return false
  end

  function service.rollback(token)
    local index = #saves
    while index > 0 and saves[index].token ~= token.data do index = index - 1 end
    local target = saves[index]
    if not target or has_newer_objects(target) then return nil, "invalidrestore" end

    local graphics_index = #graphics.saved
    while graphics_index > 0 and graphics.saved[graphics_index] ~= target.graphics do
      graphics_index = graphics_index - 1
    end
    -- Some graphics callbacks use a separate graphics stack; do not restore
    -- an outer frame through that isolated stack.
    if graphics_index == 0 then return nil, "invalidrestore" end

    for i = #files, target.file_count + 1, -1 do
      local file = files[i]
      if not file.data.callback_target then streams.close(file) end
      streams.discard(file)
      files[i] = nil
    end
    for _, saved in ipairs(target.storage) do
      local data, contents = saved.data, saved.contents
      if saved.fixed_length then
        table.move(contents, 1, saved.fixed_length, 1, data)
      else
        for key in pairs(data) do
          if contents[key] == nil then data[key] = nil end
        end
        for key, value in pairs(contents) do data[key] = value end
      end
      local object = saved.object
      object.length, object.capacity = saved.length, saved.capacity
    end
    resources.rollback(target.resources)
    vm.packing, vm.currentglobal = target.packing, target.global
    vm.object_format = target.object_format
    graphics.install_snapshot(target.graphics.state)
    for i = #graphics.saved, graphics_index, -1 do graphics.saved[i] = nil end
    for i = #saves, index, -1 do saves[i] = nil end
    return true
  end
  vm.save_restore = service
end
return install
