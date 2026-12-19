-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/filter/index.html sha256=e6957cd3b562a333ac6e2fb3e8129b54140900a85275f7d4e9a16fabff9eb3b3
{!PSCommand#apply:"filter"}
{!PSStack:"source name -> file"}
{!PSStack:"source params name -> file"}
{!PSStack:"target name -> file"}
{!PSStack:"target params name -> file"}
{!PSStack:"target recordsize /RunLengthEncode -> file"}
{!PSStack:"target params recordsize /RunLengthEncode -> file"}
{!PSStack:"source EODCount EODString /SubFileDecode -> file"}
{!PSStack:"source params EODCount EODString /SubFileDecode -> file"}
{!PSStack:"source params /SubFileDecode -> file"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local name = vm.name_text(s[n])
  if not name then return nil, "typecheck" end
  local first, params, count, marker = n - 1, nil, nil, nil
  if name == "RunLengthEncode" then
    if first < 2 then return nil, "stackunderflow" end
    count = vm.scalar_value(s[first])
    if math.type(count) ~= "integer" then return nil, "typecheck" end
    if count < 0 then return nil, "rangecheck" end
    first = first - 1
  elseif name == "SubFileDecode" and vm.composite_kind(s[first]) ~= "dict" then
    if first < 3 then return nil, "stackunderflow" end
    count, marker = s[first - 1], s[first]
    first = first - 2
  end
  if vm.composite_kind(s[first]) == "dict" then
    params, first = s[first], first - 1
    if first < 1 then return nil, "stackunderflow" end
  end
  local file, err = vm.streams.open(s[first], params, name, count, marker)
  if not file then return nil, err end
  for i = n, first + 1, -1 do s[i] = nil end
  s[first] = file
  return true
end
return {name = "filter", apply = apply}
