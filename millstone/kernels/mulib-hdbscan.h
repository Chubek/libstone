#ifndef MULIB_HDBSCAN_H
#define MULIB_HDBSCAN_H
#include "mulib-nlp-process.h"

/* JSON object with vectors and optional min_cluster_size -> labels (-1 for noise) and membership probabilities. Requires hdbscan.
 * File descriptor and status contract follows mulib_nlp_process. */
static inline int
mulib_hdbscan_run(int input, int output)
{
    static char program[] =
        "import json, sys, hdbscan, numpy as np\n"
        "r = json.load(sys.stdin)\n"
        "model = hdbscan.HDBSCAN(min_cluster_size=r.get('min_cluster_size', 5))\n"
        "model.fit(np.asarray(r['vectors'], dtype=float))\n"
        "json.dump(dict(labels=model.labels_.tolist(), probabilities=model.probabilities_.tolist()), sys.stdout, allow_nan=False)\n";
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
