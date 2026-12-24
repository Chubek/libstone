-- CCAMR/Lua API design sketch; proposed host bindings.
-- The result is a candidate proof, not a trusted theorem object.
local function arith(state)
  return tactics.sequence {
    tactics.unfold("arithmetic_defs"),
    tactics.simp("arithmetic"),
    tactics.try(tactics.ring()),
    tactics.try(tactics.smt())
  }(state)
end
henpecked.register_tactic("arith", arith)
