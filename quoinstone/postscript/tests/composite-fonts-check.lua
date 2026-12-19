local vm = new(8)
install_execution(vm)
vm.font_resources = new_resources(vm)
install_composite_fonts(vm)
local cmaps = vm.composite_fonts
local key = vm.name_new("Composite", false)

local function array(items)
  local result = vm.composite_new("array", #items)
  for i = 1, #items do result.data[i] = items[i] end
  return result
end
local function bytes(text)
  local result = vm.composite_new("string", #text)
  for i = 1, #text do result.data[i] = string.byte(text, i) end
  return result
end
local function put(dict, name, value)
  assert(vm.dictionary_put(dict, name, value))
end
local function get(dict, name)
  return dict.data[assert(vm.dictionary_index(dict, name))].value
end
local function run(stack, error)
  vm.stack = stack
  local previous = {table.unpack(stack)}
  local ok, err = op.apply(vm)
  if error then
    assert(not ok and err == error, err)
    assert(#vm.stack == #previous)
    for i = 1, #previous do assert(vm.stack[i] == previous[i]) end
  else
    assert(ok, err)
    assert(vm.stack[1] == false)
  end
end

local cmap = vm.dictionary_new(5)
vm.dictionaries[#vm.dictionaries + 1] = cmap
put(cmap, "CMapName", key)
put(cmap, "CMapType", 1)
put(cmap, "CIDSystemInfo", array({vm.null, vm.null}))
local lo, hi = bytes("\x80\x40"), bytes("\x80\xff")
local code = bytes("\x80\x45")
local dst = vm.name_new("A", false)

if op.name == "begincmap" then
  cmap.writable = false
  run({false}, "invalidaccess")
  cmap.writable = true
  run({false})
  run({false}, "rangecheck")
  return true
end
assert(cmaps.begin_cmap())
if op.name == "beginbfchar" or op.name == "begincodespacerange" then
  run({}, "stackunderflow")
  run({false, 0.5}, "typecheck")
  run({false, -1}, "rangecheck")
  run({false, 70000}, "limitcheck")
  run({false, 1})
  assert(#vm.stack == 1)
  run({false, 1}, "rangecheck")
  return true
end

vm.stack = {1}
assert(cmaps.begin_block("codespace"))
if op.name == "endcodespacerange" then
  run({}, "stackunderflow")
  run({false, false, hi}, "typecheck")
  run({false, hi, lo}, "rangecheck")
  lo.readable = false
  run({false, lo, hi}, "invalidaccess")
  lo.readable = true
  run({false, lo, hi})
  assert(#vm.stack == 1 and cmaps.end_cmap())
  return true
end
vm.stack = {lo, hi}
assert(cmaps.end_block("codespace"))

if op.name == "usefont" then
  run({}, "stackunderflow")
  run({false, true}, "typecheck")
  run({false, -1}, "rangecheck")
  run({false, 1})
  assert(#vm.stack == 1 and cmap.data.cmap_builder.font == 1)
  return true
end
vm.stack = {1}
assert(cmaps.begin_block("bfchar"))
if op.name == "endbfchar" then
  run({}, "stackunderflow")
  run({false, code, true}, "typecheck")
  run({false, code, lo}, "rangecheck")
  run({false, code, dst})
  assert(#vm.stack == 1 and cmaps.end_cmap())
  return true
end
if op.name == "endcmap" then
  run({false}, "rangecheck")
end
vm.stack = {code, dst}
assert(cmaps.end_block("bfchar"))
if op.name == "endcmap" then
  run({false})
  assert(#vm.stack == 1 and not get(cmap, "CodeMap").writable)
  run({false}, "undefined")
  return true
end
assert(cmaps.end_cmap())
assert(op.name == "composefont")

local leaf = vm.dictionary_new(6)
local build = array({})
build.executable = true
put(leaf, "FontType", 3)
put(leaf, "FontMatrix", array({1, 0, 0, 1, 0, 0}))
put(leaf, "FontBBox", array({0, 0, 0, 0}))
put(leaf, "Encoding", array({dst}))
put(leaf, "BuildGlyph", build)
assert(vm.font_resources.define("Leaf", leaf))
assert(vm.font_resources.put("CMap", "Map", cmap, false))

local descendants = array({leaf})
run({}, "stackunderflow")
run({false, key, cmap, false}, "typecheck")
run({false, key, false, descendants}, "typecheck")
run({false, key, vm.dictionary_new(0), descendants}, "invalidfont")
run({false, key, vm.name_new("Missing", false), descendants}, "undefinedresource")
run({false, key, cmap, array({vm.name_new("Missing", false)})}, "undefinedresource")
assert(vm.font_resources.defined_font("Composite") == nil)
descendants.readable = false
run({false, key, cmap, descendants}, "invalidaccess")
descendants.readable = true
vm.currentglobal = true
run({false, key, cmap, descendants}, "invalidaccess")
vm.currentglobal = false

vm.limit = 4
run({false, key, cmap, descendants})
local first = vm.stack[2]
assert(#vm.stack == 2 and not first.writable and vm.font_resources.is_font(first))
assert(get(first, "CMap") == cmap and get(first, "FontType") == 0)
assert(get(first, "FDepVector").data[1] == leaf and get(first, "Encoding").data[1] == 0)
assert(vm.font_resources.defined_font("Composite") == first)
descendants.data[1] = vm.null
assert(get(first, "FDepVector").data[1] == leaf)
local next_byte, selected, glyph = cmaps.decode(first, code, 1)
assert(next_byte == 3 and selected == leaf and glyph == dst)
run({false, key, vm.name_new("Map", false), array({vm.name_new("Leaf", false)})})
assert(vm.stack[2] ~= first)
run({false, key, bytes("Map"), array({bytes("Leaf")})})
assert(vm.stack[2] ~= first and vm.font_resources.defined_font("Composite") == vm.stack[2])
return true
