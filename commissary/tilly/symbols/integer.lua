return {decode = function(s)
  if s:match("^%-?%d+$") then return tonumber(s) end
end}
