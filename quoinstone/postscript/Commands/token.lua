-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/token/index.html sha256=fdc774f9ecdf8e0dce64579985d18837648d1a670e185be5bc819dc7ca41e99b
{!PSCommand#apply:"token"}
{!PSStack:"string -> remainder object true"}
{!PSStack:"string -> false"}
{!PSStack:"file -> object true"}
{!PSStack:"file -> false"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local input = s[n]
  local kind = vm.composite_kind(input)
  if kind ~= "string" and kind ~= "file" then return nil, "typecheck" end
  if not input.readable then return nil, "invalidaccess" end
  local source, pos
  if kind == "file" then
    source, pos = vm.streams.input(input)
    if not source then return nil, pos end
  else
    source, pos = vm.composite_bytes(input), 1
  end
  local object, nextpos, err = vm.read_token(source, pos)
  if err then return nil, err end
  if object == nil then
    if kind == "file" then input.data.pos = nextpos end
    s[n] = false
    return true
  end
  if kind == "file" then
    if n >= vm.limit then return nil, "stackoverflow" end
    input.data.pos = nextpos
    s[n], s[n + 1] = object, true
    return true
  end
  if n + 2 > vm.limit then return nil, "stackoverflow" end
  local consumed = nextpos - 1
  s[n] = vm.composite_view(input, consumed, input.length - consumed)
  s[n + 1], s[n + 2] = object, true
  return true
end
return {name = "token", apply = apply}
