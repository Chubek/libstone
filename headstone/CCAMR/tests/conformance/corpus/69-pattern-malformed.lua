-- Lua's malformed-pattern diagnostics, empty matches, and %f frontiers.
local function malform(p, m)
  m = m or "malformed"
  local r, msg = pcall(string.find, "a", p)
  print(not r and msg:find(m) ~= nil)
end
malform("(.", "unfinished capture")
malform(".)", "invalid pattern capture")
malform("[a")
malform("[]")
malform("%")
malform("%f", "missing")
print(string.gsub("a b cd", " *", "-"))
print((string.find("a", "%f[a]")), (string.find("aba", "%f[%z]")))
print(select(2, string.gsub("abc", "", ".")))
