local vm = new(12)
install_graphics(vm)
install_execution(vm)
local r = new_resources(vm)
vm.font_resources = r

local function array(items, kind)
  local value = vm.composite_new(kind or "array", #items)
  for i = 1, #items do value.data[i] = items[i] end
  return value
end
local function name(text)
  return vm.name_new(text, false)
end
local function run(stack, expected_error)
  vm.stack = stack
  local before = {table.unpack(stack)}
  local ok, err = op.apply(vm)
  if expected_error then
    assert(not ok and err == expected_error, err)
    assert(#vm.stack == #before)
    for i = 1, #before do assert(vm.stack[i] == before[i]) end
  else
    assert(ok, err)
  end
end
local function field(font, key)
  return font.data[assert(vm.dictionary_index(font, key))].value
end

local selector, builder
local build = {name = "test_build", apply = function()
  selector = vm.stack[2]
  vm.stack[1], vm.stack[2] = nil, nil
  if builder then return builder() end
  vm.stack[1], vm.stack[2] = 2, 3
  return r.set_metrics(2)
end}
vm.register(build.name, build)
local proc = array({build})
proc.executable = true
local function define(key, method, encoding, mode)
  local font = vm.dictionary_new(6)
  for k, v in pairs({
    FontType = 3, FontMatrix = array({1, 0, 0, 1, 0, 0}),
    FontBBox = array({0, 0, 10, 10}), Encoding = encoding,
    WMode = mode, [method] = proc,
  }) do
    assert(vm.dictionary_put(font, k, v))
  end
  assert(r.define(key, font))
  return font
end
local encoding = array({name("A"), name(".notdef"), name("A")})
local font = define("Demo", "BuildGlyph", encoding)
local g = vm.graphics

if op.name == "findencoding" then
  run({}, "stackunderflow")
  run({false, name("Missing")}, "undefinedresource")
  local key = vm.composite_new("string", 3)
  key.data[1], key.data[2], key.data[3] = 68, 101, 109
  key.readable = false
  run({false, key}, "invalidaccess")
  key.readable = true
  assert(r.put("Encoding", "Dem", encoding, false))
  vm.limit = 2
  run({false, key})
  assert(#vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == encoding)
elseif op.name == "selectfont" then
  local key = name("Demo")
  run({key}, "stackunderflow")
  run({false, key, true}, "typecheck")
  run({false, key, array({1, 2})}, "rangecheck")
  local matrix = array({4, 1, -2, 3, 5, 6}, "packedarray")
  matrix.readable = false
  run({false, key, matrix}, "invalidaccess")
  matrix.readable = true
  local string_key = vm.composite_new("string", 4)
  for i = 1, 4 do string_key.data[i] = string.byte("Demo", i) end
  string_key.readable = false
  run({false, string_key, matrix}, "invalidaccess")
  string_key.readable = true
  run({false, string_key, matrix})
  assert(#vm.stack == 1 and vm.stack[1] == false)
  local derived = g.current.font
  assert(field(derived, "OrigFont") == font)
  for i = 1, 6 do assert(field(derived, "FontMatrix").data[i] == matrix.data[i]) end
  local lookups = 0
  vm.register("findfont", {name = "findfont", apply = function()
    lookups = lookups + 1
    if vm.name_text(vm.stack[#vm.stack]) == "Error" then return nil, "rangecheck" end
    vm.stack[#vm.stack] = font
    return true
  end})
  vm.limit = 3
  run({vm.mark, key, 0})
  assert(#vm.stack == 1 and vm.stack[1] == vm.mark and lookups == 0)
  assert(field(g.current.font, "FontMatrix").data[1] == 0)
  run({false, name("Fallback"), 2.5})
  assert(#vm.stack == 1 and vm.stack[1] == false and lookups == 1)
  assert(field(g.current.font, "FontMatrix").data[4] == 2.5)
  derived = g.current.font
  run({false, name("Error"), 2}, "rangecheck")
  assert(g.current.font == derived)
elseif op.name == "glyphshow" then
  run({}, "stackunderflow")
  run({false, 0}, "typecheck")
  run({false, name("A")}, "invalidfont")
  g.current.font = font
  run({false, name("B")}, "nocurrentpoint")
  g.current.point = {10, 20}
  run({false, name("B")})
  assert(selector == name("B") and #vm.stack == 1 and vm.stack[1] == false)
  assert(g.current.point[1] == 12 and g.current.point[2] == 23)
  g.current.font = define("Char", "BuildChar", encoding)
  run({false, name("A")})
  assert(selector == 0)
  run({false, name("B")})
  assert(selector == 1)
  g.current.font = define("NoFallback", "BuildChar", array({name("A")}))
  local point = g.current.point
  run({false, name("B")}, "invalidfont")
  assert(g.current.point == point)
  vm.limit = 1
  run({name("A")}, "stackoverflow")
elseif op.name == "rootfont" then
  vm.register(currentfont.name, currentfont)
  run({}, "invalidfont")
  g.current.font = font
  run({false})
  assert(#vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == font)
  vm.limit = 1
  run({false}, "stackoverflow")
elseif op.name == "setcachedevice2" then
  run({false}, "stackunderflow")
  run({false, 2, 3, 0, 0, 1, 1, 5, 7, 11, 13}, "undefined")
  builder = function()
    vm.stack = {false, 2, 3, 0, 0, 1, 1, 5, 7, 11, false}
    local ok, err = op.apply(vm)
    assert(not ok and err == "typecheck" and #vm.stack == 11)
    vm.stack[11] = 13
    assert(op.apply(vm))
    assert(#vm.stack == 1 and vm.stack[1] == false)
    assert(g.current.ctm[5] == 19 and g.current.ctm[6] == 27)
    return true
  end
  g.current.font = define("Vertical", "BuildGlyph", encoding, 1)
  g.current.point = {30, 40}
  assert(r.show_glyph(name("A")))
  assert(g.current.point[1] == 35 and g.current.point[2] == 47)
else
  local text = vm.composite_new("string", 2)
  text.data[1], text.data[2] = 65, 66
  local numbers = array({-2, 5, false}, "packedarray")
  run({false}, "stackunderflow")
  run({false, 1, numbers}, "typecheck")
  run({false, text, array({1})}, "rangecheck")
  numbers.readable = false
  run({false, text, numbers}, "invalidaccess")
  numbers.readable = true
  run({false, text, numbers}, "invalidfont")
  g.current.font = font
  run({false, text, numbers}, "nocurrentpoint")
  g.current.point = {10, 20}
  run({false, text, numbers})
  assert(#vm.stack == 1 and vm.stack[1] == false)
  local x, y = 10, 23
  if op.name == "xshow" then x, y = 13, 20 end
  assert(g.current.point[1] == x and g.current.point[2] == y)
end
return true
