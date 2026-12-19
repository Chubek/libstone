-- Byte-oriented PostScript lexical scanner. It returns source spans rather than
-- VM objects, so the object and execution layers can share their own identity
-- and access representation. Positions are one-based; finish is exclusive.
local function whitespace(b)
  return b == 0 or b == 9 or b == 10 or b == 12 or b == 13 or b == 32
end

local function delimiter(b)
  return b == 40 or b == 41 or b == 60 or b == 62 or b == 91 or
         b == 93 or b == 123 or b == 125 or b == 47 or b == 37
end

local function binary_type(b)
  return b and b >= 128 and b <= 159
end

local function number_layout(r, real_allowed)
  local little = r >= 128
  if little then r = r - 128 end
  if r <= 31 then return 4, little, r end
  if r <= 47 then return 2, little, r - 32 end
  if real_allowed and r <= 49 then return 4, little, nil, r == 49 end
end

local function scan(source, pos, binary_enabled)
  local n = #source
  local i = pos or 1
  while i <= n do
    local b = string.byte(source, i)
    if whitespace(b) then
      i = i + 1
    elseif b == 37 then
      repeat
        i = i + 1
        b = string.byte(source, i)
      until not b or b == 10 or b == 13
    else
      break
    end
  end
  if i > n then return nil, i end
  local start = i
  local b = string.byte(source, i)
  local kind, width, little, scale, native, count
  if binary_enabled ~= false and binary_type(b) then
    local size
    if b <= 131 then
      local count = string.byte(source, i + 1)
      if not count then return nil, start, "syntaxerror" end
      local endian = b % 2 == 0 and ">" or "<"
      local header = count == 0 and 8 or 4
      if i + header - 1 > n then return nil, start, "syntaxerror" end
      if header == 8 then
        count, size = string.unpack(endian .. "I2I4", source, i + 2)
      else
        size = string.unpack(endian .. "I2", source, i + 2)
      end
      if size < header + count * 8 or size > n - i + 1 then
        return nil, start, "syntaxerror"
      end
      if size > 1024 * 1024 then return nil, start, "limitcheck" end
      i = i + size
      return {kind = "binary_sequence", start = start, finish = i,
              text = string.sub(source, start, i - 1), header = header, count = count}, i
    elseif b >= 132 and b <= 136 then
      width = b <= 133 and 4 or (b <= 135 and 2 or 1)
      little, scale = b % 2 == 1, 0
      size = 1 + width
    elseif b == 137 then
      local r = string.byte(source, i + 1)
      if not r then return nil, start, "syntaxerror" end
      width, little, scale = number_layout(r, false)
      if not width then return nil, start, "syntaxerror" end
      size = 2 + width
    elseif b >= 138 and b <= 140 then
      size, width, little, native = 5, 4, b == 139, b == 140
    elseif b == 141 or b == 145 or b == 146 then size = 2
    elseif b == 142 then
      local length = string.byte(source, i + 1)
      if not length then return nil, start, "syntaxerror" end
      size = 2 + length
    elseif b == 143 or b == 144 then
      local a, c = string.byte(source, i + 1, i + 2)
      if not c then return nil, start, "syntaxerror" end
      size = 3 + (b == 143 and a * 256 + c or c * 256 + a)
    elseif b == 149 then
      if i + 3 > n then return nil, start, "syntaxerror" end
      width, little, scale, native = number_layout(string.byte(source, i + 1), true)
      if not width then return nil, start, "syntaxerror" end
      count = string.unpack(little and "<I2" or ">I2", source, i + 2)
      size = 4 + count * width
    else
      return nil, start, "syntaxerror"
    end
    if i + size - 1 > n then return nil, start, "syntaxerror" end
    kind = "binary"
    i = i + size
  elseif b == 40 then
    kind = "string"
    local depth = 1
    i = i + 1
    while i <= n and depth > 0 do
      b = string.byte(source, i)
      if b == 92 then
        i = i + 1
        if i <= n and string.byte(source, i) == 13 and
           string.byte(source, i + 1) == 10 then i = i + 1 end
      elseif b == 40 then depth = depth + 1
      elseif b == 41 then depth = depth - 1 end
      i = i + 1
    end
    if depth ~= 0 then return nil, start, "syntaxerror" end
  elseif b == 60 then
    local nextb = string.byte(source, i + 1)
    if nextb == 60 then
      kind = "dict_begin"
      i = i + 2
    else
      kind = nextb == 126 and "ascii85" or "hex"
      i = i + (nextb == 126 and 2 or 1)
      local closed = false
      while i <= n do
        b = string.byte(source, i)
        if kind == "ascii85" and b == 126 and string.byte(source, i + 1) == 62 then
          i = i + 2
          closed = true
          break
        elseif kind == "hex" and b == 62 then
          i = i + 1
          closed = true
          break
        end
        i = i + 1
      end
      if not closed then return nil, start, "syntaxerror" end
    end
  elseif b == 62 then
    if string.byte(source, i + 1) ~= 62 then return nil, start, "syntaxerror" end
    kind = "dict_end"
    i = i + 2
  elseif b == 41 then
    return nil, start, "syntaxerror"
  elseif b == 91 or b == 93 or b == 123 or b == 125 then
    kind = "delimiter"
    i = i + 1
  else
    if b == 47 then
      i = i + 1
      if string.byte(source, i) == 47 then
        kind = "immediate_name"
        i = i + 1
      else
        kind = "literal_name"
      end
    else
      kind = "word"
    end
    while i <= n do
      b = string.byte(source, i)
      if whitespace(b) or delimiter(b) or (binary_enabled ~= false and binary_type(b)) then break end
      i = i + 1
    end
  end
  return {kind = kind, start = start, finish = i,
          text = string.sub(source, start, i - 1), width = width,
          little = little, scale = scale, native = native, count = count}, i
end

return scan
