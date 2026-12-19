-- Reference: PostScript Language Reference, third edition, selectfont (p. 656), §5.1.2; guide page absent.
{!PSCommand#apply:"selectfont"}
{!PSStack:"key scale ->"}
{!PSStack:"key matrix ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local key, transform = s[n - 1], s[n]
  local resources = vm.font_resources
  local font
  if vm.name_text(key) or vm.composite_kind(key) == "string" then
    local name, err = vm.dictionary_key(key)
    if err then return nil, err end
    font = resources.defined_font(name)
  end

  local working = s
  if not font then
    -- Execute the name, so redefinitions (including aliases) are honored.
    -- Keep the original operands until lookup and transformation both succeed.
    local lookup = vm.composite_new("array", 1)
    lookup.executable = true
    lookup.data[1] = vm.name_new("findfont", true)
    working = {}
    table.move(s, 1, n - 1, 1, working)
    vm.stack = working
    local ok, err = vm.call(lookup)
    vm.stack = s
    if not ok then return nil, err end
    font = working[#working]
    if font == nil then return nil, "stackunderflow" end
  end

  local selected, err
  if type(vm.scalar_value(transform)) == "number" then
    selected, err = resources.scale(font, transform)
  else
    selected, err = resources.transform(font, transform)
  end
  if not selected then return nil, err end
  vm.graphics.current.font, vm.graphics.current.root_font = selected, nil
  if working == s then
    s[n - 1], s[n] = nil, nil
  else
    for i = n, 1, -1 do s[i] = nil end
    table.move(working, 1, #working - 1, 1, s)
  end
  return true
end
return {name = "selectfont", apply = apply}
