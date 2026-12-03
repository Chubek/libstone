-- Companion CCAMR-style declaration for the "wave" IR.
--
-- The AUTHORITATIVE semantic definition is the public declaration
-- dialect.sem.json (protocol dynamo.semantic-model/v1). This facet file exists
-- so the project satisfies the pinned dynamo.ir/v1 manifest: it names the IR and
-- points readers at the declarative model. It deliberately contains NO host
-- behaviour and NO hardcoded opcode switch; Dynamo derives every operation,
-- builder, verifier, interpreter, analysis, rewrite, proof and synthesis rule
-- from the shared canonical model (host/include/dynamo/semantic.hpp).
local wave = {
  protocol = "dynamo.semantic-model/v1",
  name = "wave",
  representation = "wave",
  declaration = "dialect.sem.json",
  lowering = "contracts/lowering.contract.json",
}
return wave
