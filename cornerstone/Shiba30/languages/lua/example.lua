local function count_words(words)
    local counts = {}
    for _, word in ipairs(words) do
        counts[word] = (counts[word] or 0) + 1
    end
    return counts
end

local words <const> = {"oak", "ash", "oak"}
return count_words(words)
