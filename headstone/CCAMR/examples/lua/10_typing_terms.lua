local int = typing.lookup("Int64")
local float = typing.lookup("Float64")
local number = typing.lookup("Number")
local string_type = typing.lookup("String")
local numeric = int | float

assert(typing.is_subtype(numeric, number))
assert(typing.is_subtype(int & number, int))
assert(typing.is_subtype(number -> string_type, int -> string_type))
assert(typing.is_subtype(typing.lookup("Callable"), typing.lookup("Closure")))

local calls = 0
local even = typing.NewTerm("EvenNumber", function(ctx)
    calls = calls + 1
    return math.type(ctx.value) == "integer" and ctx.value % 2 == 0
end)
assert(typing.is_subtype(even, even | int) and calls == 0)
assert(even({value = 42}) and not typing.call(even, {value = 7}))
assert(calls == 2)
return calls
