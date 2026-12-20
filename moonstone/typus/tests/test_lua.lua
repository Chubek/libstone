package.path = "./lua/?.lua;" .. package.path
local typus = require("typus")

local b = typus.book("Demo")
assert(b:primitive("Token") == b)
b:opaque("Handle"):alias("Text", "String"):newtype("UserId", "Int")
 :record("Entry", {{"key", "String"}, {"value", "A"}}, {{"A", "Type"}})
 :variant("Option", {{"None", {}}, {"Some", {"A"}}}, {{"A", "Type"}})
assert(b:source() == [[module Demo
primitive Token : Type
opaque Handle : Type
alias Text = String
newtype UserId = Int
record Entry(A : Type) { key : String value : A }
variant Option(A : Type) { None Some(A) }
]])

assert(typus.book("Test"):primitive("Box", "Type", {{"A", "Type"}}):source() ==
       "module Test\nprimitive Box(A : Type) : Type\n")
local function rejects(fn) assert(not pcall(fn)) end
rejects(function() typus.book("bad name") end)
rejects(function() typus.book("_") end)
rejects(function() b:alias("X", "Int\nprimitive Bad : Type") end)
rejects(function() b:record("R", {{"x", "Int"}, [3] = {"y", "Int"}}) end)
rejects(function() b:variant("V", {{"C", {"Int", bad = "Bool"}}}) end)
rejects(function() b:record("R", {{"x"}}) end)
rejects(function() b:alias("A", "") end)
print("Lua builder tests passed")
