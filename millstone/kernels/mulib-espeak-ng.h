#ifndef MULIB_ESPEAK_NG_H
#define MULIB_ESPEAK_NG_H
#include "mulib-nlp-process.h"

/* UTF-8 text -> IPA text using an installed eSpeak NG voice, e.g. "fa".
 * File descriptor and status contract follows mulib_nlp_process. */
static inline int
mulib_espeak_ng_phonemize(const char *voice, int input, int output)
{
    char *args[] = {(char *)"espeak-ng", (char *)"-q", (char *)"--ipa",
                    (char *)"-b", (char *)"1", (char *)"-v", (char *)voice,
                    (char *)"--stdin", NULL};
    if (!voice || !*voice) return EINVAL;
    return mulib_nlp_process(args, input, output);
}
#endif
