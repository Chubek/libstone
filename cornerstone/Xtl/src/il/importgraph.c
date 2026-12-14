#include "pipeline.h"

#include <string.h>

/* Static dependency hints for inspection. Resolution of files and packages
 * stays with Tcl's runtime; substitutions and dynamic heads yield no edge. */
const Xtl_WordSeg *Xtl_ILImportTarget(const Xtl_ILInsn *insn) {
    const Xtl_Command *cmd = insn->callCmd;
    const char *head = insn->callHead;
    if (strcmp(head, "source") == 0 || strcmp(head, "::source") == 0) {
        const Xtl_WordSeg *option;
        if (cmd->nwords == 2) return Xtl_ILLiteralWord(&cmd->words[1]);
        if (cmd->nwords != 4) return NULL;
        option = Xtl_ILLiteralWord(&cmd->words[1]);
        if (option && strcmp(option->text, "-encoding") == 0 &&
            Xtl_ILLiteralWord(&cmd->words[2])) {
            return Xtl_ILLiteralWord(&cmd->words[3]);
        }
    } else if (strcmp(head, "package") == 0 || strcmp(head, "::package") == 0) {
        size_t name = 2;
        const Xtl_WordSeg *subcommand, *candidate;
        if (cmd->nwords <= name) return NULL;
        subcommand = Xtl_ILLiteralWord(&cmd->words[1]);
        if (!subcommand || strcmp(subcommand->text, "require") != 0) return NULL;
        candidate = Xtl_ILLiteralWord(&cmd->words[name]);
        if (candidate && strcmp(candidate->text, "-exact") == 0) {
            if (cmd->nwords != 5) return NULL;
            candidate = Xtl_ILLiteralWord(&cmd->words[3]);
        }
        return candidate;
    }
    return NULL;
}
