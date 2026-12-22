-- Lua and CCAMR share this generator.
local out = "api " .. model.name .. "\n"
for i = 1, #model.methods do
  local m = model.methods[i]
  out = out .. m.name .. "("
  for j = 1, #m.args do
    if j > 1 then out = out .. ", " end
    out = out .. m.args[j].type
  end
  out = out .. ") -> " .. m.type .. "\n"
end
return out
