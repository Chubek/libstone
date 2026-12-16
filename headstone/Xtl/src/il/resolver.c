#include "pipeline.h"

const char *Xtl_ILResolveHead(const Xtl_Command *cmd) {
    const Xtl_WordSeg *literal;
    if (!cmd || cmd->nwords == 0) return NULL;
    literal = Xtl_ILLiteralWord(&cmd->words[0]);
    return literal ? literal->text : NULL;
}
