#ifndef MULIB_VEC2TEXT_H
#define MULIB_VEC2TEXT_H
#include "mulib-nlp-process.h"

/* JSON object with encoder and matching embedding rows -> reconstructed strings. Requires vec2text and its pretrained corrector.
 * File descriptor and status contract follows mulib_nlp_process. */
static inline int
mulib_vec2text_run(int input, int output)
{
    static char program[] =
        "import json, sys, torch, vec2text\n"
        "r = json.load(sys.stdin)\n"
        "model = vec2text.load_pretrained_corrector(r['encoder'])\n"
        "vectors = torch.tensor(r['vectors'], dtype=torch.float32, device=model.model.device)\n"
        "if vectors.ndim != 2:\n"
        "    raise ValueError('expected embedding rows')\n"
        "json.dump(vec2text.invert_embeddings(embeddings=vectors, corrector=model), sys.stdout)\n";
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
