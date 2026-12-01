print(string.gsub("abc", "%w", string.upper))
print(string.gsub("one, two", "(%w+)", function(w) return #w end))
local replacements = setmetatable({one = false}, {
    __index = function(_, word) return word:upper() end,
})
local replaced, count = string.gsub("one two", "%w+", replacements)
assert(replaced == "one TWO" and count == 2)
