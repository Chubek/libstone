local source = arg[1] or [[let add x y = x + y
let inc = add(1)
if 0 < 1 then inc(41) else 0]]
local input = asdl.make("program", "Source", {text=source})
local result = asdl.logistics(input)
local output = asdl.destruct(result)
print(output)
