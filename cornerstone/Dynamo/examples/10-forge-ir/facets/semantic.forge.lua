-- CCAMR-style companion declaration for the "forge" IR.
-- The sizable core IR for the Forge worked project.
-- The AUTHORITATIVE executable semantics are the public
-- dynamo.semantic-model/v1 declaration (forge.sem.json); this facet file is a
-- declarative companion so the project satisfies the pinned dynamo.ir/v1
-- manifest. It contains NO host behaviour and NO hardcoded opcode switch.
-- Dynamo derives every operation, builder, verifier and facet from the
-- canonical model (host/include/dynamo/semantic.hpp).
local forge = {
  protocol = "dynamo.semantic-model/v1",
  name = "forge",
  declaration = "forge.sem.json",
}
return forge
