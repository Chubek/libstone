local function make_session(vm, encode_page, emit_page, emit_stdout)
  local device = vm.graphics.device
  local streams = vm.streams
  local stdout

  function vm.stdout()
    if not stdout or stdout.data.closed then
      stdout = vm.composite_new("file", 0)
      stdout.global, stdout.readable = true, false
      stdout.data.standard_output = true
    end
    return stdout
  end

  local write, flush, close = streams.write, streams.flush, streams.close
  function streams.write(file, bytes)
    if not file.data.standard_output then return write(file, bytes) end
    if not file.writable or file.data.closed then return nil, "invalidaccess" end
    if not emit_stdout(bytes) then return nil, "limitcheck" end
    return true
  end
  function streams.flush(file)
    -- Writes to stdout are already delivered to the host capture.
    if file.data.standard_output then return true end
    return flush(file)
  end
  function streams.close(file)
    if not file.data.standard_output then return close(file) end
    file.data.closed = true
    return true
  end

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
      local token, after, scan_error, start, kind = vm.read_object(source, pos)
      if scan_error then return finish(after - 1, scan_error) end
      if token == nil then break end
      pos = after
      local ok, err = vm.run(token, kind == "binary_sequence")
      if not ok then return finish(start - 1, err) end
      if vm.quit_requested then break end
    end
    return finish(0, "")
  end

  return submission
end
return make_session
