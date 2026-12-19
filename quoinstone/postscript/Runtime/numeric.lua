-- PostScript 3.2 numeric-token conversion, independent of the source scanner.
-- Returns number, nil; or nil, "notnumber" for a name; or nil, "limitcheck".
-- The configured numeric model is signed 64-bit integers and binary64 reals.
local function digit(c)
  if c >= 48 and c <= 57 then return c - 48 end
  if c >= 65 and c <= 90 then return c - 65 + 10 end
  if c >= 97 and c <= 122 then return c - 97 + 10 end
end

local function parse(text)
  if type(text) ~= "string" or #text == 0 then return nil, "notnumber" end
  local n = #text
  local hash = string.find(text, "#", 1, true)
  if hash then
    if hash == 1 or hash == n then return nil, "notnumber" end
    local base = 0
    for i = 1, hash - 1 do
      local c = string.byte(text, i)
      if c < 48 or c > 57 then return nil, "notnumber" end
      base = base * 10 + c - 48
      if base > 36 then return nil, "notnumber" end
    end
    if base < 2 then return nil, "notnumber" end
    -- Accumulate unsigned bits in two 32-bit limbs to avoid signed overflow.
    local hi, lo, overflow = 0, 0, false
    for i = hash + 1, n do
      local d = digit(string.byte(text, i))
      if not d or d >= base then return nil, "notnumber" end
      local low = lo * base + d
      local high = hi * base + low // 4294967296
      if high >= 4294967296 then overflow = true end
      hi, lo = high % 4294967296, low % 4294967296
    end
    if overflow then return nil, "limitcheck" end
    return (hi << 32) | lo
  end

  local i = 1
  local c = string.byte(text, i)
  if c == 43 or c == 45 then i = i + 1 end
  local digits, real = 0, false
  while i <= n do
    c = string.byte(text, i)
    if c < 48 or c > 57 then break end
    digits, i = digits + 1, i + 1
  end
  if i <= n and string.byte(text, i) == 46 then
    real, i = true, i + 1
    while i <= n do
      c = string.byte(text, i)
      if c < 48 or c > 57 then break end
      digits, i = digits + 1, i + 1
    end
  end
  if digits == 0 then return nil, "notnumber" end
  if i <= n and (string.byte(text, i) == 69 or string.byte(text, i) == 101) then
    real, i = true, i + 1
    c = string.byte(text, i)
    if c == 43 or c == 45 then i = i + 1 end
    local start = i
    while i <= n do
      c = string.byte(text, i)
      if c < 48 or c > 57 then break end
      i = i + 1
    end
    if i == start then return nil, "notnumber" end
  end
  if i <= n then return nil, "notnumber" end
  local value = tonumber(text)
  if value == nil or value ~= value or value == math.huge or value == -math.huge then
    return nil, "limitcheck"
  end
  if real and math.type(value) == "integer" then return value + 0.0 end
  return value
end

-- Install conversion helpers without modifying the reader or scanner. String
-- operands use only their first token, like the PostScript token operator.
local function install(vm, scan)
  vm.numeric_parse = parse
  function vm.numeric_operand(obj)
    if type(obj) == "number" then return obj end
    if vm.composite_kind(obj) ~= "string" then return nil, "typecheck" end
    if not obj.readable then return nil, "invalidaccess" end
    local bytes = {}
    for i = 1, obj.length do bytes[i] = string.char(obj.data[obj.offset + i]) end
    local source = table.concat(bytes)
    local token, pos, err = (vm.scan or scan)(source, 1)
    if err then return nil, err end
    if not token then return nil, "syntaxerror" end
    if token.kind == "word" then
      local value, why = parse(token.text)
      if why == "notnumber" then return nil, "typecheck" end
      return value, why
    end
    -- Let the object reader diagnose malformed nonnumeric objects.
    local _, _, readerr = vm.read_object(source, 1)
    if readerr then return nil, readerr end
    return nil, "typecheck"
  end
end
return {parse = parse, install = install}
