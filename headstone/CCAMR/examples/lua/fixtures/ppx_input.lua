-- External PPX demo: the filter turns the integer literal 41 into 42.
{!Inspect#amount}
local amount: Int64 = 41
assert(amount == 42, "apply the example PPX filter")
return amount
