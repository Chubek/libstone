#ifndef MULIB_METER_H
#define MULIB_METER_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-meter: bounded Levenshtein comparison of a metrical pattern and an
 * observed stress/quantity sequence.
 * 1. Purpose: measure the edit distance between a caller-supplied metrical
 *    template and an observed sequence, with optional alignment diagnostics.
 * 2. Request: {"pattern": [short string|int,...] or string (characters),
 *    "observed": same, optional "options": object}. Options:
 *    mode="distance"|"alignment"|"normalized" (default "distance");
 *    sub_cost=1..4 (default 1); normalize="none"|"nfc"|"nfd"|"nfkc"|"nfkd"
 *    (default "none"); max_len=1..512 (default 256). Units <=64 code points.
 * 3. Response: distance mode is the integer edit distance (baseline);
 *    normalized mode is the float 1 - d/(max(n,m)*sub_cost), 1.0 for two
 *    empty sequences; alignment mode is {"distance":int,"operations":[...],
 *    "substitutions":int,"insertions":int,"deletions":int}, where an operation
 *    is ["match",i,j], ["substitute",i,j], ["delete",i] or ["insert",j] with
 *    zero-based indices into pattern/observed, in forward order.
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: full dynamic-programming matrix d[i][j] with insertion and
 *    deletion cost 1, substitution cost sub_cost (0 for equal tokens);
 *    backtrace prefers match/substitute, then delete, then insert for stable
 *    ties. Token equality is Python equality after optional Unicode
 *    normalization; no phonological feature weighting. O(n*m) time and
 *    O(n*m) integers, bounded by (max_len+1)^2 <= 263169 cells; lengths
 *    above max_len are rejected. No randomness, finite integer costs.
 * 7. Simplification: replaces rapidfuzz's C implementation with the same
 *    unit-cost Levenshtein recurrence over JSON tokens (rapidfuzz accepted
 *    hashable sequences); no C-level speedups, no Jaro/OSA metrics, no
 *    stress-weighting or foot structure, and no pronunciation lexicon.
 */
static inline int mulib_meter_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_len\", 256, 1, 512)\n    mode = choice_opt(o, \"mode\", \"distance\", (\"distance\", \"alignment\", \"normalized\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    sub = int_opt(o, \"sub_cost\", 1, 1, 4)\n    a = unit_seq(r, \"pattern\", cap, nfc, allow_int=True)\n    b = unit_seq(r, \"observed\", cap, nfc, allow_int=True)\n    if len(a) > cap or len(b) > cap: fail(\"sequence exceeds max_len\")\n    d = edit_table(a, b, sub)\n    dist = d[len(a)][len(b)]\n    if mode == \"distance\": return dist\n    if mode == \"normalized\":\n        denom = max(len(a), len(b))*sub\n        return 1.0 - (float(dist)/denom if denom else 0.0)\n    ops = align_ops(a, b, d, sub)\n    return {\"distance\": dist, \"operations\": ops,\n            \"substitutions\": sum(1 for p in ops if p[0] == \"substitute\"),\n            \"insertions\": sum(1 for p in ops if p[0] == \"insert\"),\n            \"deletions\": sum(1 for p in ops if p[0] == \"delete\")}\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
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
