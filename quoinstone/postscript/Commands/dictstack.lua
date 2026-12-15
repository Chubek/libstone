-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/dictstack/index.html sha256=38c74864f71edc7e9257df878916c643ada5698431ac78678fae55715718d0f8
{!PSCommand#apply:"dictstack"}
{!PSStack:"array -> subarray"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local a, ds = s[n], vm.dictionaries
  if vm.composite_kind(a) ~= "array" then return nil, "typecheck" end
  if not a.writable then return nil, "invalidaccess" end
  if a.length < #ds then return nil, "rangecheck" end
  for i = 1, #ds do
    if not vm.composite_storable(a, ds[i]) then return nil, "invalidaccess" end
  end
  for i = 1, #ds do a.data[a.offset + i] = ds[i] end
  s[n] = vm.composite_view(a, 0, #ds)
  return true
end
return {name = "dictstack", apply = apply}
