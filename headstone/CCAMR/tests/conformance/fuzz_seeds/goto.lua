local n = 0
for i = 1, 10 do
  if i % 3 == 0 then goto continue end
  n = n + i
  ::continue::
end
return n
