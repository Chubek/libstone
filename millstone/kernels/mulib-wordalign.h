#ifndef MULIB_WORDALIGN_H
#define MULIB_WORDALIGN_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/*
 * Align source rows to target columns from a similarity matrix, locally or globally.
 * Request: similarities (required nonempty R x C numeric matrix), params (optional object);
 * R<=1024, C<=1024, R*C<=1048576, all entries finite.
 * Options: mode="argmax"|"hungarian"|"threshold" (default argmax); threshold=float
 * (default 0, mode threshold only, minimum similarity for a link); return_scores=bool
 * (default false).
 * Response: baseline is a list of R column indices (argmax, ties by smallest column).
 * hungarian gives a one-to-one maximum-sum assignment with -1 for unassigned rows;
 * threshold gives -1 where the row maximum is below threshold. With return_scores the
 * response is {"alignment": list, "scores": list} (0.0 for -1 links).
 * Errors: invalid request emits exactly {"error": "<diagnostic>"} and sys.exit(2);
 * mulib_nlp_process returns 2. Success returns 0 with strict JSON (allow_nan=False).
 * Deps: stdlib json/sys/math/hashlib, numpy, scipy.optimize.linear_sum_assignment;
 * POSIX batch backend mulib-nlp-process.h.
 * Algorithm: argmax/threshold scan each row; hungarian solves max sum of similarities via
 * scipy's Jonker-Volgenant linear_sum_assignment on -similarities (exact rectangular
 * assignment). Complexity O(R*C) for argmax/threshold and O(min(R,C)^2 * max(R,C))
 * for the assignment; bounded by the caps above, deterministic (no RNG).
 * Simplifications: no grow-diag-final symmetrization, no NULL links to a source word, no
 * alignment models or posterior decoding; rectangular assignment leaves excess rows with -1.
 */
static inline int mulib_wordalign_run(int input, int output)
{
    if (input < 3 || output < 3 || input == output) return EINVAL;
    static const char p0[] =
        "import json, sys, math, hashlib\n"
        "import numpy as np\n"
        "\n"
        "def fail(msg):\n"
        "    sys.stdout.write(json.dumps({\"error\": str(msg)}, allow_nan=False) + \"\\n\")\n"
        "    sys.stdout.flush()\n"
        "    sys.exit(2)\n"
        "\n"
        "def num(x, what):\n"
        "    if isinstance(x, bool) or not isinstance(x, (int, float)):\n"
        "        fail(what + \" must be a finite number\")\n"
        "    try:\n"
        "        v = float(x)\n"
        "    except (OverflowError, ValueError):\n"
        "        fail(what + \" must be a finite number\")\n"
        "    if not math.isfinite(v):\n"
        "        fail(what + \" must be a finite number\")\n"
        "    return v\n"
        "\n"
        "def integer(x, what, lo, hi):\n"
        "    if isinstance(x, bool) or not isinstance(x, int) or x < lo or x > hi:\n"
        "        fail(what + \" must be an integer in [\" + str(lo) + \",\" + str(hi) + \"]\")\n"
        "    return x\n"
        "\n"
        "def boolean(x, what):\n"
        "    if not isinstance(x, bool):\n"
        "        fail(what + \" must be a boolean\")\n"
        "    return x\n"
        "\n"
        "def string(x, what, maxlen):\n"
        "    if not isinstance(x, str) or len(x) > maxlen:\n"
        "        fail(what + \" must be a string of length <= \" + str(maxlen))\n"
        "    return x\n"
        "\n"
        "def seq(x, what, maxlen, nonempty=False):\n"
        "    if (not isinstance(x, list) or len(x) > maxlen or\n"
        "            (nonempty and len(x) == 0)):\n"
        "        fail(what + \" must be a list of length <= \" + str(maxlen) +\n"
        "             (\" (nonempty)\" if nonempty else \"\"))\n"
        "    return x\n"
        "\n"
        "def matrix(x, what, max_rows, max_cols):\n"
        "    rows = seq(x, what, max_rows, True)\n"
        "    if not isinstance(rows[0], list):\n"
        "        fail(what + \" must be a matrix\")\n"
        "    cols = len(rows[0])\n"
        "    if cols == 0 or cols > max_cols:\n"
        "        fail(what + \" has an invalid column count\")\n"
        "    out = np.empty((len(rows), cols), dtype=np.float64)\n"
        "    for i, row in enumerate(rows):\n"
        "        if not isinstance(row, list) or len(row) != cols:\n"
        "            fail(what + \" must be rectangular\")\n"
        "        for j, v in enumerate(row):\n"
        "            out[i, j] = num(v, what + \" element\")\n"
        "    return out\n"
        "\n"
        "def vector(x, what, maxlen, cols=None):\n"
        "    vals = seq(x, what, maxlen)\n"
        "    if cols is not None and len(vals) != cols:\n"
        "        fail(what + \" has wrong length\")\n"
        "    return np.asarray([num(v, what + \" element\") for v in vals], dtype=np.float64)\n"
        "\n"
        "def params_of(r):\n"
        "    p = r.get(\"params\", {})\n"
        "    if p is None:\n"
        "        p = {}\n"
        "    if not isinstance(p, dict):\n"
        "        fail(\"params must be an object\")\n"
        "    return p\n"
        "\n"
        "def opt(p, key, default):\n"
        "    return p[key] if key in p else default\n"
        "\n"
        "def check_keys(d, allowed, what):\n"
        "    for k in d:\n"
        "        if k not in allowed:\n"
        "            fail(\"unknown \" + what + \": \" + str(k))\n"
        "\n"
        "def need(r, key):\n"
        "    if key not in r:\n"
        "        fail(\"missing field: \" + key)\n"
        "    return r[key]\n"
        "\n"
        "def strict(result):\n"
        "    json.dumps(result, allow_nan=False, default=lambda x: x.item())\n"
        "    json.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n"
        "\n"
        "def tolist(a):\n"
        "    return np.asarray(a, dtype=np.float64).tolist()\n"
        "\n"
        "def l2rows(a):\n"
        "    n = np.linalg.norm(a, axis=1, keepdims=True)\n"
        "    return np.divide(a, n, out=np.zeros_like(a), where=n > 1e-12)\n"
        "\n"
        "def hashed(word, salt):\n"
        "    return hashlib.sha256((salt + \"\\x00\" + word).encode(\"utf-8\")).digest()\n"
        "\n"
        "def finite(a, what):\n"
        "    a = np.asarray(a, dtype=np.float64)\n"
        "    if not np.all(np.isfinite(a)):\n"
        "        fail(what + \" produced a non-finite value\")\n"
        "    return a\n"
        "\n"
        "def run():\n"
        "    try:\n"
        "        r = json.load(sys.stdin)\n"
        "    except Exception:\n"
        "        fail(\"invalid JSON request\")\n"
        "    if not isinstance(r, dict):\n"
        "        fail(\"request must be a JSON object\")\n"
        "    strict(compute(r))\n"
        "\n";
    static const char p1[] =
        "from scipy.optimize import linear_sum_assignment\n"
        "\n"
        "def compute(r):\n"
        "    check_keys(r, {\"similarities\", \"params\"}, \"field\")\n"
        "    s = matrix(need(r, \"similarities\"), \"similarities\", 1024, 1024)\n"
        "    if s.shape[0] * s.shape[1] > 1048576:\n"
        "        fail(\"similarities exceeds 1048576 entries\")\n"
        "    p = params_of(r)\n"
        "    check_keys(p, {\"mode\", \"threshold\", \"return_scores\"}, \"option\")\n"
        "    mode = string(opt(p, \"mode\", \"argmax\"), \"mode\", 32)\n"
        "    if mode not in (\"argmax\", \"hungarian\", \"threshold\"):\n"
        "        fail(\"mode must be argmax, hungarian or threshold\")\n"
        "    threshold = num(opt(p, \"threshold\", 0.0), \"threshold\")\n"
        "    scores_out = boolean(opt(p, \"return_scores\", False), \"return_scores\")\n"
        "    if mode != \"threshold\" and \"threshold\" in p:\n"
        "        fail(\"threshold option requires mode threshold\")\n"
        "    rows, cols = s.shape\n"
        "    if mode == \"argmax\":\n"
        "        align = [int(np.argmax(s[i])) for i in range(rows)]\n"
        "    elif mode == \"threshold\":\n"
        "        align = []\n"
        "        for i in range(rows):\n"
        "            j = int(np.argmax(s[i]))\n"
        "            align.append(j if s[i, j] >= threshold else -1)\n"
        "    else:\n"
        "        ri, ci = linear_sum_assignment(-s)\n"
        "        align = [-1] * rows\n"
        "        for i, j in zip(ri, ci):\n"
        "            align[int(i)] = int(j)\n"
        "    scores = [float(s[i, j]) if j >= 0 else 0.0 for i, j in enumerate(align)]\n"
        "    if scores_out:\n"
        "        return {\"alignment\": align, \"scores\": scores}\n"
        "    return align\n"
        "\n"
        "try:\n"
        "    run()\n"
        "except SystemExit:\n"
        "    raise\n"
        "except Exception:\n"
        "    fail(\"internal computation error\")\n";
    char program[sizeof(p0) + sizeof(p1) - 1];
    strcpy(program, p0);
    strcat(program, p1);
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
