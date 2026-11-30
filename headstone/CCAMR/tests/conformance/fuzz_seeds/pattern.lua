local t = {}
for k, v in string.gmatch("a=1,b=22,c=333", "(%a+)=(%d+)") do t[#t + 1] = k .. v end
local s = string.gsub("hello world", "(%w+)", "<%1>")
return s .. table.concat(t, ",")
