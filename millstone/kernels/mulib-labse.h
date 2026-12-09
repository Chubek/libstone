#ifndef MULIB_LABSE_H
#define MULIB_LABSE_H
#include "mulib-nlp-process.h"

/* UTF-8 JSON array of sentences -> normalized embedding rows. Requires sentence-transformers and LaBSE weights.
 * File descriptor and status contract follows mulib_nlp_process. */
static inline int
mulib_labse_run(int input, int output)
{
    static char program[] =
        "import json, sys\n"
        "from sentence_transformers import SentenceTransformer\n"
        "texts = json.load(sys.stdin)\n"
        "if not isinstance(texts, list) or not all(isinstance(s, str) for s in texts):\n"
        "    raise ValueError('expected an array of sentences')\n"
        "model = SentenceTransformer('sentence-transformers/LaBSE')\n"
        "json.dump(model.encode(texts, normalize_embeddings=True).tolist(), sys.stdout)\n";
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
