local words = {}
for w in string.gmatch("one two three", "%a+") do words[#words + 1] = w end
print(table.concat(words, "|"))
local pairsout = {}
for k, v in string.gmatch("a=1,b=22,c=333", "(%a+)=(%d+)") do
  pairsout[#pairsout + 1] = k .. ":" .. v
end
print(table.concat(pairsout, ";"))
local pos = ""
for s, e in string.gmatch("abc def", "()%a+()") do pos = pos .. s .. "-" .. e .. " " end
print(pos)
local count = 0
for _ in string.gmatch("aaaa", "a") do count = count + 1 end
print(count)
local first = string.match("key=value", "(%w+)=(%w+)")
print(first)
