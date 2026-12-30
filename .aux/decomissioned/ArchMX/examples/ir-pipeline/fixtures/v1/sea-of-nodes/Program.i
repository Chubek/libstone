/* ArchML Program.i fixture: Sea-of-Nodes schema v1.
 *
 * IDs are dense and declarations are ordered.  This minimal graph has one
 * pinned start node and no inputs.
 */
ARCHML_IR_PROGRAM_BEGIN(ARCHML_IR_PROGRAM_SCHEMA, 1u, 0u);
ARCHML_IR_NODE(
    0u,
    ARCHML_IR_NODE_START,
    0u,
    ARCHML_IR_FLAG_PINNED,
    ARCHML_IR_NODE_NONE,
    0u,
    0u);
ARCHML_IR_ROOT(0u);
ARCHML_IR_PROGRAM_END();
