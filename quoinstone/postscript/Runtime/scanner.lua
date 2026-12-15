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

local function scan(source, pos)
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
  local kind
  if b == 40 then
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
      if whitespace(b) or delimiter(b) then break end
      i = i + 1
    end
  end
  return {kind = kind, start = start, finish = i,
          text = string.sub(source, start, i - 1)}, i
end

return scan
