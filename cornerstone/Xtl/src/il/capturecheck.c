#include "pipeline.h"

#include <limits.h>
#include <stdint.h>

int Xtl_ILCheckCapture(const Xtl_Command *cmd) {
    size_t w;
    if (!cmd || !cmd->words || cmd->nwords == 0 || cmd->nwords > INT_MAX ||
        cmd->nwords > SIZE_MAX / sizeof(*cmd->words)) return 0;
    for (w = 0; w < cmd->nwords; w++) {
        const Xtl_Word *word = &cmd->words[w];
        size_t s;
        if (!word->segs || word->nsegs == 0 ||
            word->nsegs > SIZE_MAX / sizeof(*word->segs)) return 0;
        for (s = 0; s < word->nsegs; s++) {
            const Xtl_WordSeg *seg = &word->segs[s];
            if (seg->kind < WORD_BARE || seg->kind > WORD_BRACED ||
                !seg->text || seg->len > INT_MAX) return 0;
        }
    }
    return 1;
}
