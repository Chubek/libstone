-- CCAMR-style companion declaration for the "forgeopt" IR.
-- The four semantic facets + pipeline stage contract set.
-- The AUTHORITATIVE executable semantics are the public
-- dynamo.semantic-model/v1 declaration (../10-forge-ir/forge.sem.json); this facet file is a
-- declarative companion so the project satisfies the pinned dynamo.ir/v1
-- manifest. It contains NO host behaviour and NO hardcoded opcode switch.
-- Dynamo derives every operation, builder, verifier and facet from the
-- canonical model (host/include/dynamo/semantic.hpp).
local forgeopt = {
  protocol = "dynamo.semantic-model/v1",
  name = "forgeopt",
  declaration = "../10-forge-ir/forge.sem.json",
}
return forgeopt
