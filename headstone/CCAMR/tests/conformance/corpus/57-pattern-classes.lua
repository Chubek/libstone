-- Locale-dependent character classes. In the C locale Lua's %a %d %s %w %l %u
-- %p %c %x classes are byte predicates, so a hermetic implementation must agree
-- exactly; this program is differential against reference Lua 5.4 and does not
-- depend on the host locale being anything other than C/POSIX.
local sample = "aB 12_x!\tz Q"
print(string.match(sample, "%a+"))
print(string.match(sample, "%d+"))
print(string.match(sample, "%s"))
print(string.match(sample, "%w+"))
print(string.match(sample, "%l+"), string.match(sample, "%u+"))
print(string.match(sample, "%p"))
print(string.match(sample, "%c"):byte())
print(string.match("0x1F", "%x+"))
print(select(2, string.gsub(sample, "%a", "*")))
print(select(2, string.gsub(sample, "%s", "_")))
-- Negated and complemented sets, plus a singleton class inside a set.
print(string.match(sample, "%A+"))
print(string.match(sample, "[^%w]+"))
print(string.match(sample, "[%a%d]+"))
-- Anchored and frontier patterns use the same class engine.
print(string.match("  42  ", "^%s*(%d+)%s*$"))
print(("a,b,,c"):gsub(",", ";"))
print(string.find(sample, "%u", 1))
assert(string.match("x\0z", "%z") == "\0")
assert(string.match("\0z", "%Z") == "z")
assert(string.match("z\0", "[%z]") == "\0")
