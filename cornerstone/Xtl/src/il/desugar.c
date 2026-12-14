#include "pipeline.h"

#include <string.h>

/* A single segment with no effective substitutions can be read as a literal
 * for static analysis. Keep the original syntax for the actual CALL. */
const Xtl_WordSeg *Xtl_ILLiteralWord(const Xtl_Word *word) {
    const Xtl_WordSeg *seg;
    if (word->isExpand || word->nsegs != 1) return NULL;
    seg = &word->segs[0];
    if (memchr(seg->text, '\\', seg->len) ||
        memchr(seg->text, '\0', seg->len)) return NULL;
    if (seg->kind != WORD_BRACED &&
        (memchr(seg->text, '$', seg->len) ||
         memchr(seg->text, '[', seg->len))) return NULL;
    return seg;
}
