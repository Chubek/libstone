-- Standalone building blocks, not an implementation of PostScript resources
-- or fonts. The embedding VM must connect resource categories, save/restore,
-- font validation and graphics/execution before exposing font operators.
local function new(vm)
  local local_entries, global_entries, checkpoints = {}, {}, {}
  local service = {}

  local function scope(global)
    if global then return global_entries end
    return local_entries
  end

  -- Category and key are already-normalized names. Entries wrap the value so
  -- that false is distinct from an absent definition.
  function service.put(category, key, value, global)
    if type(category) ~= "string" or type(key) ~= "string" or value == nil or
       type(global) ~= "boolean" then return nil, "typecheck" end
    local entries = scope(global)
    if not entries[category] then entries[category] = {} end
    entries[category][key] = {value = value}
    return true
  end

  function service.get(category, key, global)
    if type(category) ~= "string" or type(key) ~= "string" or
       type(global) ~= "boolean" then return nil, "typecheck" end
    local category_entries = scope(global)[category]
    local entry = category_entries and category_entries[key]
    if not entry then return nil end
    return entry.value, nil, true
  end

  function service.remove(category, key, global)
    if type(category) ~= "string" or type(key) ~= "string" or
       type(global) ~= "boolean" then return nil, "typecheck" end
    local category_entries = scope(global)[category]
    if category_entries then category_entries[key] = nil end
    return true
  end

  -- Snapshots cover only mappings, not mutations of resource objects. The VM's
  -- save/restore implementation must restore those objects independently.
  function service.checkpoint()
    local snapshot = {}
    for category, entries in pairs(local_entries) do
      local copy = {}
      for key, entry in pairs(entries) do copy[key] = entry end
      snapshot[category] = copy
    end
    local token = {}
    checkpoints[#checkpoints + 1] = {token = token, snapshot = snapshot}
    return token
  end

  function service.rollback(token)
    local index
    for i = #checkpoints, 1, -1 do
      if checkpoints[i].token == token then index = i; break end
    end
    if not index then return nil, "invalidrestore" end
    local_entries = checkpoints[index].snapshot
    for i = #checkpoints, index, -1 do checkpoints[i] = nil end
    return true
  end

  -- PLRM 3rd ed. makefont: concatenate the existing FontMatrix with the
  -- supplied transformation. Inputs are readable VM array views; output is
  -- fresh host-side numeric data, not a PostScript font or array object.
  function service.font_matrix(font_matrix, transform)
    local a, b = font_matrix, transform
    local ak, bk = vm.composite_kind(a), vm.composite_kind(b)
    if (ak ~= "array" and ak ~= "packedarray") or
       (bk ~= "array" and bk ~= "packedarray") then return nil, "typecheck" end
    if not a.readable or not b.readable then return nil, "invalidaccess" end
    if a.length ~= 6 or b.length ~= 6 then return nil, "rangecheck" end
    local x, y = {}, {}
    for i = 1, 6 do
      local av, bv = a.data[a.offset + i], b.data[b.offset + i]
      if type(av) ~= "number" or type(bv) ~= "number" then return nil, "typecheck" end
      x[i], y[i] = av * 1.0, bv * 1.0
    end
    local out = {
      x[1]*y[1]+x[2]*y[3], x[1]*y[2]+x[2]*y[4],
      x[3]*y[1]+x[4]*y[3], x[3]*y[2]+x[4]*y[4],
      x[5]*y[1]+x[6]*y[3]+y[5], x[5]*y[2]+x[6]*y[4]+y[6]
    }
    for i = 1, 6 do
      if out[i] - out[i] ~= 0 then return nil, "undefinedresult" end
    end
    return out
  end
  return service
end
return new
