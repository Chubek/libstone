local words = {"pear", "apple", "fig", "kiwi"}
table.sort(words, function(a, b) return #a < #b end)
print(table.concat(words, ","))
local nums = {3, 1, 2}
table.sort(nums, function(a, b) return a > b end)
print(table.concat(nums, ","))
