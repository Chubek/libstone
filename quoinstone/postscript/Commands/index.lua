-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/psindex/index.html sha256=6292a8c3f4bf27f7890f4e1a536242eb30ccfb76f81d37df3295d2c24e7f50cb
{!PSCommand#apply:"index"}
{!PSStack:"anyn ... any0 n -> anyn ... any0 anyn"}
local function apply(vm)
  local s = vm.stack
  local depth = #s
  if depth < 1 then return nil, "stackunderflow" end
  local n = vm.scalar_value(s[depth])
  if math.type(n) ~= "integer" then return nil, "typecheck" end
  if n < 0 then return nil, "rangecheck" end
  if n >= depth - 1 then return nil, "stackunderflow" end
  s[depth] = s[depth - 1 - n]
  return true
end
return {name = "index", apply = apply}
