for _, f in ipairs{io.stdin, io.stdout, io.stderr} do
  print(type(f), io.type(f), type(f.read), type(f.close))
end
print(getmetatable(io.stdin) == getmetatable(io.stderr), getmetatable(io.stdout).__name)
for _, fmt in ipairs{"%010c", "%.10c", "%0.34s", "%#i", "%3.1p",
                       "%F", "%", "%1" .. string.rep("0", 40) .. ".3d"} do
  local ok, err = pcall(string.format, fmt, 10)
  print(ok, err:match("invalid .*"))
end
print(string.format("%--------3d", 3))
local ok, err = pcall(table.sort, {1, 2, 3, 4}, function() return true end)
print(ok, err:match("invalid order.*"))
local mt = {__lt = function(a,b) return a.k < b.k end}
local t = {setmetatable({k=3}, mt), setmetatable({k=1}, mt)}
table.sort(t)
print(t[1].k, t[2].k, select("#", debug.gethook()), debug.gethook() == nil)
local empty = assert(load("error('test')", ""))
local ok, msg = pcall(empty)
print(debug.getinfo(empty, "S").short_src, ok, msg)
