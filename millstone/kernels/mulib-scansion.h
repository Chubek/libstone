#ifndef MULIB_SCANSION_H
#define MULIB_SCANSION_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-scansion: rank metrical templates against an observed stress or
 * quantity sequence by bounded Levenshtein distance.
 * 1. Purpose: choose the closest metrical template for a caller-supplied
 *    observed pattern among named caller-supplied templates.
 * 2. Request: {"observed": [short string|int,...] or string (characters),
 *    "patterns": {name: sequence,...}, optional "options": object}.
 *    Options: mode="rank"|"detail" (default "rank"); top_k=0..256 (default
 *    0 = all); tie_break="stable"|"name" (default "stable", preserving
 *    JSON object insertion order on equal distances as in the baseline;
 *    "name" iterates names lexicographically); sub_cost=1..4
 *    (default 1); normalize="none"|"nfc"|"nfd"|"nfkc"|"nfkd" (default
 *    "none"); max_len=1..256 (default 64); max_patterns=1..256 (default 64).
 * 3. Response: rank mode is a sorted list of [name,distance] (baseline),
 *    truncated to top_k when nonzero; detail mode is a list of {"name":str,
 *    "distance":int,"similarity":float,"operations":[...]} in the same order,
 *    with operation tuples as documented in mulib-meter.h.
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: one full DP matrix per template using insertion/deletion
 *    cost 1 and substitution cost sub_cost, exact token equality after
 *    optional Unicode normalization; stable sort by distance, optionally
 *    iterating names lexicographically first. O(K*n*m) time, O(n*m) live memory with
 *    K <= max_patterns <= 256 and (n+1)*(m+1) <= (max_len+1)^2 <= 66049
 *    cells per matrix; default work <= 64*65*65 = 270400 cells. No
 *    randomness; floats are finite.
 * 7. Simplification: replaces rapidfuzz Levenshtein with a documented pure
 *    Python recurrence; no metrical hierarchy, foot substitution, caesura,
 *    line-level evidence or pronunciation lexicon is inferred.
 */
static inline int mulib_scansion_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_len\", 64, 1, 256)\n    npat = int_opt(o, \"max_patterns\", 64, 1, 256)\n    mode = choice_opt(o, \"mode\", \"rank\", (\"rank\", \"detail\"))\n    topk = int_opt(o, \"top_k\", 0, 0, 256)\n    tie = choice_opt(o, \"tie_break\", \"stable\", (\"stable\", \"name\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    sub = int_opt(o, \"sub_cost\", 1, 1, 4)\n    if \"patterns\" not in r or not isinstance(r[\"patterns\"], dict):\n        fail(\"patterns must be an object\")\n    if len(r[\"patterns\"]) > npat: fail(\"too many patterns\")\n    obs = unit_seq(r, \"observed\", cap, nfc, allow_int=True)\n    rows = []\n    items = (r[\"patterns\"].items() if tie == \"stable\"\n             else sorted(r[\"patterns\"].items()))\n    for name, value in items:\n        if not isinstance(name, str) or len(name) > 64:\n            fail(\"pattern name must be a short string\")\n        p = unit_seq({\"p\": value}, \"p\", cap, nfc, allow_int=True)\n        d = edit_table(p, obs, sub)\n        rows.append((name, p, d, d[len(p)][len(obs)]))\n    rows.sort(key=lambda x: x[3])\n    if topk: rows = rows[:topk]\n    if mode == \"rank\": return [[name, dist] for name, p, d, dist in rows]\n    return [{\"name\": name, \"distance\": dist,\n             \"similarity\": 1.0 - (float(dist)/(max(len(p), len(obs))*sub)\n                                  if max(len(p), len(obs))*sub else 0.0),\n             \"operations\": align_ops(p, obs, d, sub)}\n            for name, p, d, dist in rows]\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
        NULL
    };
    char program[5120];
    size_t used, idx, len;
    char *args[4];
    if (input < 3 || output < 3 || input == output) return EINVAL;
    used = 0;
    program[0] = '\0';
    for (idx = 0; chunks[idx] != NULL; ++idx) {
        len = strlen(chunks[idx]);
        if (len >= sizeof(program) - used) return EINVAL;
        memcpy(program + used, chunks[idx], len + 1);
        used += len;
    }
    args[0] = (char *)"python3";
    args[1] = (char *)"-c";
    args[2] = program;
    args[3] = NULL;
    return mulib_nlp_process(args, input, output);
}
#endif
