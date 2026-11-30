local i = 0
::top::
i = i + 1
if i < 3 then goto top end
print(i)
do
  goto done
  print("unreachable")
end
::done::
print("after")
local s = 0
for j = 1, 5 do
  if j % 2 == 0 then goto skip end
  s = s + j
  ::skip::
end
print(s)
