#ifndef MULIB_SVD_H
#define MULIB_SVD_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_svd_run: thin/full singular value decomposition of a real matrix.
 * Request (JSON object):
 *   matrix: list[list[number]], required, nonempty rectangular 2-D matrix of finite
 *     numbers, at most 512 rows/columns and 65536 elements.
 *   params (object, optional; options may also be top-level):
 *     full_matrices: bool (default false); rank: int 1..min(rows,cols) (default
 *       min(rows,cols), rank truncation of the returned factors);
 *     sign_fix: bool (default false, deterministic column-sign convention);
 *     mode: "factors" (default), "full", "reconstruct", "detail".
 * Response: "factors" -> [U, S, Vh] as nested lists (baseline shape, with U mxk,
 *   S k, Vh kxn for rank=k). "full" -> the untruncated numpy factors (rank has no
 *   effect in this mode; with full_matrices true U is mxm and Vh nxn, otherwise
 *   U is mxmin(m,n) and Vh min(m,n)xn). "reconstruct" -> the rank-k product (U*S)@Vh.
 *   "detail" -> {U, S, Vh, rank, shape, full_matrices, sign_fix, reconstruction,
 *   frobenius_norm, reconstruction_error, nuclear_norm, energy_ratio}.
 * Errors: invalid request, shape/rank/finiteness or cap violation -> exactly
 *   {"error":"<short msg>"} on stdout and sys.exit(2); unexpected internal errors
 *   (including numpy.linalg.LinAlgError) use the same stable form. Success -> 0
 *   and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib (json) and
 *   numpy.linalg.svd; no scipy/sklearn/torch, no randomized SVD.
 * Algorithm: U,S,Vh = numpy.linalg.svd(A, full_matrices=full_matrices), an exact
 *   dense LAPACK-based decomposition of the input as given (no centering is
 *   performed here; PCA in mulib-pca.h does the centering). sign_fix flips U[:,j]
 *   and Vh[j,:] together when the largest-|value| entry of U[:,j] is negative
 *   (ties -> first row). rank=k truncates to U[:,:k], S[:k], Vh[:k,:]; with
 *   full_matrices=false U is mxmin(m,n) and Vh is min(m,n)xn before truncation.
 *   energy_ratio = sum(S_k^2)/sum(S^2). Complexity O(m*n*min(m,n)) time and
 *   O(m*n) memory; caps: 512 per side, 65536 elements, k<=min(m,n).
 *   Deterministic: LAPACK SVD for a fixed input; no RNG, no seed.
 * Simplifications: sign ambiguity (U columns and Vh rows may be negated together)
 *   and rotation ambiguity inside a repeated-singular-value subspace are inherent
 *   to the SVD; sign_fix gives one reproducible convention but does not fix the
 *   rotation. Only dense real double-precision matrices are accepted; no sparse,
 *   truncated/randomized, Hermitian or complex solvers, and no convergence control.
 *   Numerically tiny singular values are returned as computed, not thresholded.
 */
static inline int mulib_svd_run(int input, int output)
{
    if (input < 3 || output < 3 || input == output) return EINVAL;
    static char program_0[] =
        "import io, json, sys, math, re\n"
        "import numpy as np\n"
        "\n"
        "MAX_ELEMENTS = 65536\n"
        "\n"
        "class _Bad(Exception):\n"
        "    pass\n"
        "\n"
        "def _fail(msg):\n"
        "    raise _Bad(msg)\n"
        "\n"
        "def _plain(x):\n"
        "    if isinstance(x, np.ndarray):\n"
        "        return _plain(x.tolist())\n"
        "    if isinstance(x, np.generic):\n"
        "        return _plain(x.item())\n"
        "    if isinstance(x, (list, tuple)):\n"
        "        return [_plain(v) for v in x]\n"
        "    if isinstance(x, dict):\n"
        "        return {str(k): _plain(v) for k, v in x.items()}\n"
        "    if isinstance(x, float):\n"
        "        if not math.isfinite(x):\n"
        "            _fail(\"non-finite result\")\n"
        "        return float(x)\n"
        "    if isinstance(x, (int, str, bool)) or x is None:\n"
        "        return x\n"
        "    _fail(\"non-serializable result\")\n"
        "\n"
        "def _write(obj):\n"
        "    buf = io.StringIO()\n"
        "    json.dump(_plain(obj), buf, allow_nan=False, sort_keys=True,\n"
        "              default=lambda x: x.item(), separators=(\",\", \":\"))\n"
        "    sys.stdout.write(buf.getvalue())\n"
        "    sys.stdout.flush()\n"
        "\n"
        "def _req(r):\n"
        "    if not isinstance(r, dict):\n"
        "        _fail(\"request must be a JSON object\")\n"
        "    return r\n"
        "\n"
        "def _params(r):\n"
        "    p = r.get(\"params\", {})\n"
        "    if p is None:\n"
        "        p = {}\n"
        "    if not isinstance(p, dict):\n"
        "        _fail(\"params must be an object\")\n"
        "    return p\n"
        "\n"
        "def _setting(r, name, default):\n"
        "    p = _params(r)\n"
        "    if name in p:\n"
        "        return p[name]\n"
        "    return r.get(name, default)\n"
        "\n"
        "def _isnum(v):\n"
        "    return isinstance(v, (int, float)) and not isinstance(v, bool)\n"
        "\n"
        "def _int(v, name, lo, hi):\n"
        "    if isinstance(v, bool) or not isinstance(v, int):\n"
        "        _fail(name + \" must be an integer\")\n"
        "    if v < lo or v > hi:\n"
        "        _fail(name + \" out of range\")\n"
        "    return int(v)\n"
        "\n"
        "def _float(v, name, lo=None, hi=None):\n"
        "    if not _isnum(v):\n"
        "        _fail(name + \" must be a number\")\n"
        "    try:\n"
        "        v = float(v)\n"
        "    except (OverflowError, ValueError):\n"
        "        _fail(name + \" must be finite\")\n"
        "    if not math.isfinite(v):\n"
        "        _fail(name + \" must be finite\")\n"
        "    if lo is not None and v < lo:\n"
        "        _fail(name + \" out of range\")\n"
        "    if hi is not None and v > hi:\n"
        "        _fail(name + \" out of range\")\n"
        "    return v\n"
        "\n"
        "def _bool(v, name):\n"
        "    if not isinstance(v, bool):\n"
        "        _fail(name + \" must be a boolean\")\n"
        "    return v\n"
        "\n"
        "def _enum(v, name, choices):\n"
        "    if not isinstance(v, str) or v not in choices:\n"
        "        _fail(name + \" must be one of \" + \", \".join(choices))\n"
        "    return v\n"
        "\n"
        "def _str(v, name, maxlen, allow_empty=False):\n"
        "    if not isinstance(v, str):\n"
        "        _fail(name + \" must be a string\")\n"
        "    if not allow_empty and len(v) == 0:\n"
        "        _fail(name + \" must not be empty\")\n"
        "    if len(v) > maxlen:\n"
        "        _fail(name + \" exceeds cap \" + str(maxlen))\n"
        "    return v\n"
        "\n"
        "def _strings(x, name, maxn, maxlen, allow_empty_list=False):\n"
        "    if not isinstance(x, list):\n"
        "        _fail(name + \" must be a list of strings\")\n"
        "    if len(x) > maxn:\n"
        "        _fail(name + \" exceeds cap \" + str(maxn))\n"
        "    if not allow_empty_list and len(x) == 0:\n"
        "        _fail(name + \" must not be empty\")\n"
        "    for v in x:\n"
        "        _str(v, name + \" entry\", maxlen)\n"
        "    return list(x)\n"
        "\n"
        "def _mode(r, choices, default=\"score\"):\n"
        "    return _enum(_setting(r, \"mode\", default), \"mode\", choices)\n"
        "\n"
        "def _seed(r, default=0):\n"
        "    return _int(_setting(r, \"seed\", default), \"seed\", 0, 2**31 - 1)\n"
        "\n"
        "def _finite(a, name):\n"
        "    if not np.isfinite(a).all():\n"
        "        _fail(name + \" must contain finite numbers\")\n"
        "\n"
        "def _matrix(x, name, maxrows, maxcols):\n"
        "    if not isinstance(x, list) or len(x) == 0:\n"
        "        _fail(name + \" must be a nonempty list of rows\")\n"
        "    if len(x) > maxrows:\n"
        "        _fail(name + \" exceeds cap \" + str(maxrows) + \" rows\")\n"
        "    d = None\n"
        "    for row in x:\n"
        "        if not isinstance(row, list) or len(row) == 0:\n"
        "            _fail(name + \" rows must be nonempty lists\")\n"
        "        if d is None:\n"
        "            d = len(row)\n"
        "            if d > maxcols:\n";
    static char program_1[] =
        "                _fail(name + \" exceeds cap \" + str(maxcols) + \" columns\")\n"
        "        elif len(row) != d:\n"
        "            _fail(name + \" must be rectangular\")\n"
        "        if len(row) * len(x) > MAX_ELEMENTS:\n"
        "            _fail(name + \" exceeds cap \" + str(MAX_ELEMENTS) + \" elements\")\n"
        "        for v in row:\n"
        "            if not _isnum(v):\n"
        "                _fail(name + \" entries must be finite numbers\")\n"
        "    try:\n"
        "        a = np.asarray(x, dtype=float)\n"
        "    except (OverflowError, ValueError, TypeError):\n"
        "        _fail(name + \" entries must be finite numbers\")\n"
        "    if a.shape != (len(x), d) or a.ndim != 2:\n"
        "        _fail(name + \" must be a 2-D matrix\")\n"
        "    _finite(a, name)\n"
        "    return a\n"
        "\n"
        "def _ndarray(x, name, maxrank=4):\n"
        "    if not isinstance(x, list) or len(x) == 0:\n"
        "        _fail(name + \" must be a nonempty nested list\")\n"
        "    def shape_of(v):\n"
        "        if not isinstance(v, list):\n"
        "            return []\n"
        "        return [len(v)] + shape_of(v[0]) if len(v) > 0 else []\n"
        "    sh = shape_of(x)\n"
        "    if len(sh) == 0 or len(sh) > maxrank:\n"
        "        _fail(name + \" rank out of range\")\n"
        "    def same(v, sh):\n"
        "        if len(v) != sh[0]:\n"
        "            return False\n"
        "        if len(sh) == 1:\n"
        "            return all(_isnum(t) and not isinstance(t, list) for t in v)\n"
        "        return all(isinstance(t, list) and same(t, sh[1:]) for t in v)\n"
        "    if not same(x, sh):\n"
        "        _fail(name + \" must be rectangular\")\n"
        "    n = 1\n"
        "    for s in sh:\n"
        "        n *= s\n"
        "    if n > MAX_ELEMENTS:\n"
        "        _fail(name + \" exceeds cap \" + str(MAX_ELEMENTS) + \" elements\")\n"
        "    try:\n"
        "        a = np.asarray(x, dtype=float)\n"
        "    except (OverflowError, ValueError, TypeError):\n"
        "        _fail(name + \" entries must be finite numbers\")\n"
        "    if tuple(sh) != a.shape:\n"
        "        _fail(name + \" must be rectangular\")\n"
        "    _finite(a, name)\n"
        "    return a\n"
        "\n"
        "def _weights(x, k, name):\n"
        "    if not isinstance(x, list) or len(x) != k:\n"
        "        _fail(name + \" must be a list of length \" + str(k))\n"
        "    out = []\n"
        "    for v in x:\n"
        "        out.append(_float(v, name + \" entry\", 0.0, 1e6))\n"
        "    if sum(out) <= 0.0:\n"
        "        _fail(name + \" must have a positive sum\")\n"
        "    return [v / sum(out) for v in out]\n"
        "\n"
        "def _dump_error(msg):\n"
        "    sys.stdout.write('{\"error\":' + json.dumps(str(msg), ensure_ascii=True) + '}')\n"
        "    sys.stdout.flush()\n"
        "\n"
        "def _main():\n"
        "    try:\n"
        "        r = _req(json.load(sys.stdin))\n"
        "        out = _compute(r)\n"
        "        rc = 0\n"
        "    except _Bad as e:\n"
        "        out, rc = {\"error\": str(e)}, 2\n"
        "    except Exception:\n"
        "        out, rc = {\"error\": \"internal computation failure\"}, 2\n"
        "    try:\n"
        "        _write(out)\n"
        "    except Exception:\n"
        "        _dump_error(\"internal computation failure\")\n"
        "        return 2\n"
        "    return rc\n"
        "\n"
        "MAX_DIM = 512\n"
        "\n"
        "def _compute(r):\n"
        "    if \"matrix\" not in r:\n"
        "        _fail(\"matrix is required\")\n"
        "    A = _matrix(r[\"matrix\"], \"matrix\", MAX_DIM, MAX_DIM)\n"
        "    m, n = A.shape\n"
        "    full = _bool(_setting(r, \"full_matrices\", False), \"full_matrices\")\n"
        "    k = _int(_setting(r, \"rank\", min(m, n)), \"rank\", 1, min(m, n))\n"
        "    sign_fix = _bool(_setting(r, \"sign_fix\", False), \"sign_fix\")\n"
        "    mode = _mode(r, (\"factors\", \"full\", \"reconstruct\", \"detail\"), \"factors\")\n"
        "    U, S, Vh = np.linalg.svd(A, full_matrices=full)\n"
        "    if sign_fix:\n"
        "        for j in range(len(S)):\n"
        "            i = int(np.argmax(np.abs(U[:, j])))\n"
        "            if U[i, j] < 0.0:\n"
        "                U[:, j] *= -1.0\n"
        "                Vh[j, :] *= -1.0\n"
        "    Ut, St, Vt = U[:, :k].copy(), S[:k].copy(), Vh[:k, :].copy()\n"
        "    if mode == \"full\":\n"
        "        return [U, S, Vh]\n"
        "    if mode == \"factors\":\n"
        "        return [Ut, St, Vt]\n"
        "    rec = (Ut * St[None, :]) @ Vt\n"
        "    if mode == \"reconstruct\":\n"
        "        return rec\n"
        "    energy = float((S ** 2).sum())\n"
        "    return {\"U\": Ut, \"S\": St, \"Vh\": Vt, \"rank\": k, \"shape\": [int(m), int(n)],\n"
        "            \"full_matrices\": full, \"sign_fix\": sign_fix,\n"
        "            \"reconstruction\": rec,\n";
    static char program_2[] =
        "            \"frobenius_norm\": float(np.linalg.norm(A, \"fro\")),\n"
        "            \"reconstruction_error\": float(np.linalg.norm(A - rec, \"fro\")),\n"
        "            \"nuclear_norm\": float(S.sum()),\n"
        "            \"energy_ratio\": float((St ** 2).sum()) / energy if energy > 0 else 0.0}\n"
        "\n"
        "sys.exit(_main())\n";
    char program[7788 + 1];
    memcpy(program + 0, program_0, sizeof(program_0));
    memcpy(program + 3739, program_1, sizeof(program_1));
    memcpy(program + 7503, program_2, sizeof(program_2));
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
