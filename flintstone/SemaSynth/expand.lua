-- Instantiate the vocabulary of this two-bit model before YASS builds a plan.
local concrete, count = string.gsub(yass_seed, "@WORD@", "(_ BitVec 2)")
assert(count > 0, "missing @WORD@ alias in SemaSynth seed")
return concrete
