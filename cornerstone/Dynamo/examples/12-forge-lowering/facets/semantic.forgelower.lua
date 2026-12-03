-- CCAMR-style companion declaration for the "forgelower" IR.
-- The three-level lowering stack.
-- The AUTHORITATIVE executable semantics are the public
-- dynamo.semantic-model/v1 declaration (mirth.sem.json); this facet file is a
-- declarative companion so the project satisfies the pinned dynamo.ir/v1
-- manifest. It contains NO host behaviour and NO hardcoded opcode switch.
-- Dynamo derives every operation, builder, verifier and facet from the
-- canonical model (host/include/dynamo/semantic.hpp).
local forgelower = {
  protocol = "dynamo.semantic-model/v1",
  name = "forgelower",
  declaration = "mirth.sem.json",
}
return forgelower
