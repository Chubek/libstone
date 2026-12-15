local function number(text, expected, subtype)
  local value, err = parse(text)
  assert(err == nil and value == expected and math.type(value) == subtype, text)
end
local function fail(text, expected)
  local value, err = parse(text)
  assert(value == nil and err == expected, text)
end
number("0", 0, "integer")
number("-9223372036854775808", math.mininteger, "integer")
number("9223372036854775807", math.maxinteger, "integer")
number("9223372036854775808", 9223372036854775808.0, "float")
number("-9223372036854775809", -9223372036854775808.0, "float")
number("+17", 17, "integer")
number("-.002", -0.002, "float")
number("1.", 1.0, "float")
number("1E6", 1000000.0, "float")
number("2#1000", 8, "integer")
number("16#ff", 255, "integer")
number("36#z", 35, "integer")
number("16#7fffffffffffffff", math.maxinteger, "integer")
number("16#8000000000000000", math.mininteger, "integer")
number("16#ffffffffffffffff", -1, "integer")
number("2#000000000000000000000", 0, "integer")
fail("16#10000000000000000", "limitcheck")
fail("1e9999", "limitcheck")
for _, s in ipairs({"", "+", ".", "1e", "1e+", "1.2.3", "12x", "0x12",
                     "1#1", "37#1", "2#2", "16#-1", "-16#1", "2#1#0",
                     " 1", "1 ", "nan", "inf"}) do
  fail(s, "notnumber")
end
-- Malformed digits win over overflow: the entire regular token is a name.
fail("16#10000000000000000z", "notnumber")
return true
