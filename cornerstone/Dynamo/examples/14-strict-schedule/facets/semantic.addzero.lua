-- CCAMR-style companion declaration for the "addzero" IR.
--
-- The AUTHORITATIVE executable semantics are the public
-- dynamo.semantic-model/v1 declaration in ../addzero.sem.json; this facet file
-- is a declarative companion so the project satisfies the pinned dynamo.ir/v1
-- manifest. It contains no host behaviour and no opcode switch: Dynamo derives
-- every operation and the strict-schedule adapters from the canonical model.
local addzero = {
  protocol = "dynamo.semantic-model/v1",
  name = "addzero",
  declaration = "../addzero.sem.json",
}
return addzero
