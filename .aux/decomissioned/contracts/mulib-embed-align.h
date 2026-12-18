#ifndef MULIB_EMBED_ALIGN_H
#define MULIB_EMBED_ALIGN_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/*
 * Apply a supplied linear rotation to vectors, or refine it with orthogonal Procrustes alignment.
 * Request: vectors (required, n x d numeric matrix), rotation (required, d x e numeric matrix),
 * params (optional object). All numbers finite; n<=4096, d<=256, e<=256; matrices rectangular.
 * Options: mode="apply"|"procrustes" (default apply); center=bool (default false, subtract
 * column means); normalize=bool (default false, L2-normalize output rows, zero rows stay zero);
 * bias=e-vector (default zeros, apply mode only); return_rotation=bool (default false);
 * allow_reflection=bool (default true, procrustes det constraint); scale=bool (default false,
 * isotropic least-squares scale); target=n x d matrix (required for procrustes).
 * Response: baseline (apply) is the n x e list of transformed vectors; with return_rotation,
 * {"vectors": n x e list, "rotation": d x e list}; procrustes returns
 * {"rotation": d x d list, "aligned": n x d list, "scale": float, "residual": float}.
 * Errors: bad request emits exactly {"error": "<diagnostic>"} and sys.exit(2); mulib_nlp_process
 * returns 2. Success returns 0 with strict JSON (allow_nan=False). No partial results.
 * Deps: stdlib json/sys/math/hashlib, numpy; POSIX batch backend mulib-nlp-process.h.
 * Algorithm: apply is X @ R (+bias), optional centering/normalization. Procrustes forms Z=Xc@R,
 * SVD(Z^T Yc)=U S V^T, correction Q=U V^T (flip last singular direction if no reflection),
 * final rotation R@Q, aligned=s*(Z@Q), residual ||aligned-Yc||_F; ties are deterministic.
 * Complexity O(n*d*e + d^3) for SVD; work bounded by the caps above, at most 1048576 entries.
 * Numerical assumptions: float64, finite inputs, SVD of a finite matrix; non-finite intermediates
 * are rejected. No RNG (fully deterministic).
 * Simplifications: this is a single orthogonal Procrustes step on request-supplied matrices, not
 * a library-trained embedding alignment; no model or corpus is loaded and the original rotation
 * field is used as the initial transform rather than a learned mapping.
 */
static inline int mulib_embed_align_run(int input, int output)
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
        "\n"
        "def compute(r):\n";
    static const char p1[] =
        "    check_keys(r, {\"vectors\", \"rotation\", \"params\"}, \"field\")\n"
        "    x = matrix(need(r, \"vectors\"), \"vectors\", 4096, 256)\n"
        "    rot = matrix(need(r, \"rotation\"), \"rotation\", 256, 256)\n"
        "    if rot.shape[0] != x.shape[1]:\n"
        "        fail(\"rotation row count must equal vectors dimension\")\n"
        "    p = params_of(r)\n"
        "    allowed = {\"mode\", \"center\", \"normalize\", \"allow_reflection\", \"scale\",\n"
        "               \"target\", \"return_rotation\", \"bias\"}\n"
        "    check_keys(p, allowed, \"option\")\n"
        "    mode = string(opt(p, \"mode\", \"apply\"), \"mode\", 32)\n"
        "    if mode not in (\"apply\", \"procrustes\"):\n"
        "        fail(\"mode must be apply or procrustes\")\n"
        "    center = boolean(opt(p, \"center\", False), \"center\")\n"
        "    normalize = boolean(opt(p, \"normalize\", False), \"normalize\")\n"
        "    refl = boolean(opt(p, \"allow_reflection\", True), \"allow_reflection\")\n"
        "    scale = boolean(opt(p, \"scale\", False), \"scale\")\n"
        "    ret = boolean(opt(p, \"return_rotation\", False), \"return_rotation\")\n"
        "    bias = vector(opt(p, \"bias\", [0.0] * rot.shape[1]), \"bias\", 256,\n"
        "                  rot.shape[1])\n"
        "    a = x - x.mean(axis=0) if center else x\n"
        "    if mode == \"apply\":\n"
        "        z = finite(a @ rot + bias, \"transform\")\n"
        "        if normalize:\n"
        "            z = l2rows(z)\n"
        "        if ret:\n"
        "            return {\"vectors\": tolist(z), \"rotation\": tolist(rot)}\n"
        "        return tolist(z)\n"
        "    if rot.shape[1] != x.shape[1]:\n"
        "        fail(\"procrustes requires a square rotation\")\n"
        "    y = matrix(need(p, \"target\"), \"target\", 4096, 256)\n"
        "    if y.shape != x.shape:\n"
        "        fail(\"target shape must match vectors\")\n"
        "    b = y - y.mean(axis=0) if center else y\n"
        "    z = finite(a @ rot, \"initial transform\")\n"
        "    u, s, vt = np.linalg.svd(z.T @ b)\n"
        "    if not refl and np.linalg.det(u @ vt) < 0:\n"
        "        u[:, -1] *= -1.0\n"
        "        s[-1] *= -1.0\n"
        "    q = u @ vt\n"
        "    sc = 1.0\n"
        "    if scale:\n"
        "        denom = float(np.sum(z * z))\n"
        "        sc = float(np.sum(s)) / denom if denom > 0.0 else 1.0\n"
        "    aligned = finite(sc * (z @ q), \"procrustes transform\")\n"
        "    if normalize:\n"
        "        aligned = l2rows(aligned)\n"
        "    return {\"rotation\": tolist(rot @ q), \"aligned\": tolist(aligned),\n"
        "            \"scale\": sc, \"residual\": float(np.linalg.norm(aligned - b))}\n"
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
