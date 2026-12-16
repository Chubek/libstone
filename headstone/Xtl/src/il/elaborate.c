#include "pipeline.h"

#include <string.h>

#include "../runtime/xtlmt_heap.h"

static int copy_loc(Xtl_Loc *dst, const Xtl_Loc *src) {
    *dst = *src;
    if (!src->file) return 1;
    dst->file = dt_strdup(src->file);
    return dst->file != NULL;
}

void Xtl_ILFreeCommand(Xtl_Command *cmd) {
    size_t w;
    if (!cmd) return;
    for (w = 0; w < cmd->nwords; w++) {
        Xtl_Word *word = &cmd->words[w];
        size_t s;
        for (s = 0; s < word->nsegs; s++) {
            dt_free(word->segs[s].text);
            dt_free((void *)word->segs[s].loc.file);
        }
        dt_free(word->segs);
        dt_free((void *)word->loc.file);
    }
    dt_free(cmd->words);
    dt_free((void *)cmd->loc.file);
    dt_free(cmd);
}

Xtl_Command *Xtl_ILCaptureCommand(const Xtl_Command *cmd) {
    Xtl_Command *copy;
    size_t w;
    if (!Xtl_ILCheckCapture(cmd)) return NULL;
    copy = dt_calloc(1, sizeof(*copy));
    if (!copy) return NULL;
    if (!copy_loc(&copy->loc, &cmd->loc)) goto fail;
    copy->words = dt_calloc(cmd->nwords, sizeof(*copy->words));
    if (!copy->words) goto fail;
    copy->nwords = copy->cap = cmd->nwords;
    for (w = 0; w < cmd->nwords; w++) {
        const Xtl_Word *src = &cmd->words[w];
        Xtl_Word *dst = &copy->words[w];
        size_t s;
        dst->allBraced = src->allBraced;
        dst->isExpand = src->isExpand;
        if (!copy_loc(&dst->loc, &src->loc)) goto fail;
        dst->segs = dt_calloc(src->nsegs, sizeof(*dst->segs));
        if (!dst->segs) goto fail;
        dst->nsegs = dst->cap = src->nsegs;
        for (s = 0; s < src->nsegs; s++) {
            const Xtl_WordSeg *seg = &src->segs[s];
            Xtl_WordSeg *out = &dst->segs[s];
            out->kind = seg->kind;
            out->len = seg->len;
            if (!copy_loc(&out->loc, &seg->loc)) goto fail;
            out->text = dt_malloc(seg->len + 1);
            if (!out->text) goto fail;
            memcpy(out->text, seg->text, seg->len);
            out->text[seg->len] = '\0';
        }
    }
    return copy;
fail:
    Xtl_ILFreeCommand(copy);
    return NULL;
}
