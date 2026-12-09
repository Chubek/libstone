return {decode = function(s)
  if s:match('^"[^"]*"$') then return s:sub(2,-2) end
end}
