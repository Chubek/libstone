#ifndef MULIB_FAISS_H
#define MULIB_FAISS_H
#include "mulib-nlp-process.h"

/* JSON object with vectors, queries and k -> neighbor indices and squared L2 distances. Requires faiss-cpu and numpy.
 * File descriptor and status contract follows mulib_nlp_process. */
static inline int
mulib_faiss_run(int input, int output)
{
    static char program[] =
        "import json, sys, faiss, numpy as np\n"
        "r = json.load(sys.stdin)\n"
        "v = np.ascontiguousarray(r['vectors'], dtype=np.float32)\n"
        "q = np.ascontiguousarray(r['queries'], dtype=np.float32)\n"
        "k = r['k']\n"
        "if v.ndim != 2 or q.ndim != 2 or not v.shape[1] or q.shape[1] != v.shape[1] or type(k) != int or not 1 <= k <= len(v):\n"
        "    raise ValueError('invalid matrix dimensions or k')\n"
        "index = faiss.IndexFlatL2(v.shape[1])\n"
        "index.add(v)\n"
        "distances, indices = index.search(q, k)\n"
        "json.dump(dict(indices=indices.tolist(), squared_l2=distances.tolist()), sys.stdout, allow_nan=False)\n";
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
