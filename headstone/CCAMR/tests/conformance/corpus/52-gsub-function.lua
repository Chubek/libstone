print(string.gsub("abc", "%w", string.upper))
print(string.gsub("one, two", "(%w+)", function(w) return #w end))
