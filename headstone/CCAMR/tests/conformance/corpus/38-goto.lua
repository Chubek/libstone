local out = {}
for i = 1, 5 do
  if i % 2 == 0 then goto continue end
  out[#out + 1] = i
  ::continue::
end
print(table.concat(out, ","))
local i = 0
::top::
i = i + 1
if i < 3 then goto top end
print(i)
local function search(t, needle)
  for k, v in pairs(t) do
    if v == needle then goto found end
  end
  do return "missing" end
  ::found::
  return "found"
end
print(search({a = 1, b = 2}, 2))
