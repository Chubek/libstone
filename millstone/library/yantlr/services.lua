-- The standard Mune environment installs ly1 and package.loaded.ly1.
local function lower(source, match)
  if not match.matched then error("syntax error at byte " .. match.offset) end
  local code = {}
  local top = nil
  for _, cap in ipairs(match.captures) do
    if cap.rule == "number" or cap.rule == "input" then
      local text = string.sub(source, cap.offset + 1, cap.offset + cap.length)
      if cap.rule == "input" then
        code[#code+1] = {"arg", 0}
      else
        code[#code+1] = {"const", tonumber(text)}
      end
      if top ~= nil then code[#code+1] = {"add", top, #code - 1} end
      top = #code - 1
    end
  end
  if top == nil then error("no operands") end
  return {name="sum", program=code}
end

ly1.define("Services[Sum]::Lower", 2, lower)
