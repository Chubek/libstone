-- VMWeave description of the CCAMR bytecode tape ABI.
--
-- This is NOT a Lua 5.4 executor: VMWeave's instruction set is a flat cell
-- stack machine with scalar state, whereas CCAMR bytecode is a per-frame
-- register file over a tagged value ABI (see include/ccamr/bytecode.hpp and
-- include/ccamr/vmweave_runtime.hpp). This specification pins the opcode
-- numbers to include/ccamr/generated_opcodes.hpp, records each instruction's
-- operand arity, and generates a deterministic tape *structural validator*
-- (opcode/arity/flow checks). Execution lives in the reviewed hand-written
-- inline runtime; see vmweave/README.md.
--
-- Reproduction (out of tree, no consumer dependency):
--   vmweave-cli --check vmweave/ccamr_bytecode.lua
--   vmweave-cli --generate -o /tmp/ccamr-vmweave vmweave/ccamr_bytecode.lua
--   vmweave-cli --emit-c-bundle vmweave/ccamr_bytecode.lua
local v = require("vmweave")

-- {opcode, name, operands}; numbers and order match amalgam8/Opcodes.am8 and
-- include/ccamr/generated_opcodes.hpp. VMWeave validates uniqueness/pinning.
local ops = {
  {0,"NOP",{}}, {1,"LOADK",{"cell","cell"}}, {2,"LOADNIL",{"cell"}},
  {3,"LOADBOOL",{"cell","cell"}}, {4,"MOVE",{"cell","cell"}},
  {5,"VARARG",{"cell","cell"}}, {6,"ADD",{"cell","cell","cell"}},
  {7,"SUB",{"cell","cell","cell"}}, {8,"MUL",{"cell","cell","cell"}},
  {9,"DIV",{"cell","cell","cell"}}, {10,"IDIV",{"cell","cell","cell"}},
  {11,"MOD",{"cell","cell","cell"}}, {12,"POW",{"cell","cell","cell"}},
  {13,"CONCAT",{"cell","cell","cell"}}, {14,"UNM",{"cell","cell"}},
  {15,"LEN",{"cell","cell"}}, {16,"BNOT",{"cell","cell"}},
  {17,"BAND",{"cell","cell","cell"}}, {18,"BOR",{"cell","cell","cell"}},
  {19,"BXOR",{"cell","cell","cell"}}, {20,"SHL",{"cell","cell","cell"}},
  {21,"SHR",{"cell","cell","cell"}}, {22,"EQ",{"cell","cell","cell"}},
  {23,"NE",{"cell","cell","cell"}}, {24,"LT",{"cell","cell","cell"}},
  {25,"LE",{"cell","cell","cell"}}, {26,"GT",{"cell","cell","cell"}},
  {27,"GE",{"cell","cell","cell"}}, {28,"NOT",{"cell","cell"}},
  {29,"NEWTABLE",{"cell","cell","cell"}}, {30,"GETTABLE",{"cell","cell","cell"}},
  {31,"GETFIELD",{"cell","cell","cell"}}, {32,"GETINDEX",{"cell","cell","cell"}},
  {33,"GETTABLERAW",{"cell","cell","cell"}}, {34,"GETFIELDRAW",{"cell","cell","cell"}},
  {35,"GETINDEXRAW",{"cell","cell","cell"}}, {36,"SETTABLE",{"cell","cell","cell"}},
  {37,"SETFIELD",{"cell","cell","cell"}}, {38,"SETINDEX",{"cell","cell","cell"}},
  {39,"SETTABLERAW",{"cell","cell","cell"}}, {40,"SETFIELDRAW",{"cell","cell","cell"}},
  {41,"SETINDEXRAW",{"cell","cell","cell"}}, {42,"SETLIST",{"cell","cell","cell","cell"}},
  {43,"CALL",{"cell","cell","cell","cell"}}, {44,"TAILCALL",{"cell","cell"}},
  {45,"CLOSURE",{"cell","cell"}}, {46,"GETUPVAL",{"cell","cell"}},
  {47,"SETUPVAL",{"cell","cell"}}, {48,"CLOSE",{"cell"}},
  {49,"TBC",{"cell"}}, {50,"ERROR",{"cell"}}, {51,"YIELD",{"cell","cell"}},
  {52,"SAFEPOINT",{"cell"}}, {53,"JMP",{"cell"}},
  {54,"BRANCH",{"cell","label","label"}}, {55,"RETURN",{"cell","cell"}},
  {56,"METHOD",{"cell","cell","cell","cell","cell"}},
  {57,"MM",{"cell","cell","cell","cell"}}, {58,"MMUN",{"cell","cell","cell"}},
  {59,"GETMETATABLE",{"cell","cell"}}, {60,"SETMETATABLE",{"cell","cell"}},
  {61,"RESUME",{"cell","cell","cell","cell"}},
}

local flow = { JMP = "jump", BRANCH = "branch", RETURN = "halt",
               TAILCALL = "halt", ERROR = "halt" }

local function semantics(operands)
  if #operands == 0 then return "vm->ccamr_dispatched += 1u;" end
  -- No guest execution here: reject negative operands, count the dispatch.
  -- Hand-written runtime does the real work.
  return "size_t i; for(i=0;i<(size_t)"..tostring(#operands)..
    ";++i) if(vm_operand((cell)i) < 0) { vm_fail(-40); return; } "..
    "vm->ccamr_dispatched += 1u;"
end

local instructions = {}
for _, o in ipairs(ops) do
  instructions[#instructions+1] = {
    name = "OP_"..o[2], opcode = o[1], operands = o[3],
    stack_effect = "( -- )", flow = flow[o[2]] or "next",
    semantics = semantics(o[3]),
  }
end

return v.vm {
  name = "CCAMRBytecode",
  execution = "switch",
  stack = { cell = "intptr_t", capacity = 256 },
  fields = {
    { name = "ccamr_dispatched", type = "u64" },
    { name = "ccamr_value_abi", type = "u32" },
    { name = "ccamr_slot_limit", type = "u32" },
    { name = "ccamr_const_count", type = "u32" },
    { name = "ccamr_proto_count", type = "u32" },
    { name = "ccamr_upvalue_count", type = "u32" },
    { name = "ccamr_frame_limit", type = "u32" },
    { name = "ccamr_gc_epoch", type = "u64" },
    { name = "ccamr_error_code", type = "i64" },
    { name = "ccamr_yield_state", type = "u32" },
    { name = "ccamr_safepoint_pc", type = "u32" },
  },
  instructions = instructions,
}
