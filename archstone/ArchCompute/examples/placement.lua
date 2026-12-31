-- CCAMR policy: select the eligible implementation with lowest recorded score.
local best = 0
for i = 1, extens1bl("compute.count") - 1 do
    if extens1bl("compute.info", i, 0) < extens1bl("compute.info", best, 0) then
        best = i
    end
end
return best
