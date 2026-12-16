local function make_session(vm, encode_page, emit_page)
  local device = vm.graphics.device

  -- The runtime's recording device is independently usable by embedders and
  -- operator tests. A host session streams completed pages instead of
  -- retaining every page in its persistent Lua heap.
  function device.output(erase)
    if emit_page then
      local ok, page = pcall(encode_page, vm, device.marks, vm.graphics.current.page_device)
      if not ok then
        if page == "recorded page byte limit" or page == "recorded page entry limit" or
           page == "recorded pattern cell depth limit" then
          return nil, "limitcheck"
        end
        error(page, 0)
      end
      if not emit_page(page) then return nil, "limitcheck" end
    end
    if erase then device.marks = {} end
    return true
  end

  local function submission(source)
    vm.reset_execution()
    local function finish(offset, err)
      vm.reset_execution()
      return tostring(offset) .. ":" .. err .. ":" .. vm.render()
    end
    local pos = 1
    while true do
      local token, after, scan_error, start = vm.read_object(source, pos)
      if scan_error then return finish(after - 1, scan_error) end
      if token == nil then break end
      pos = after
      local ok, err = vm.run(token)
      if not ok then return finish(start - 1, err) end
      if vm.quit_requested then break end
    end
    return finish(0, "")
  end

  return submission
end
return make_session
