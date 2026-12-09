#ifndef MULIB_SLANT_RHYME_H
#define MULIB_SLANT_RHYME_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-slant-rhyme: bounded weighted edit similarity between two
 * caller-supplied rhyme tails.
 * 1. Purpose: score near-rhyme (slant rhyme) by Levenshtein similarity of
 *    phoneme sequences, with optional weighting of the line-final unit.
 * 2. Request: {"left":[short string|int,...] or string (characters),
 *    "right":same, optional "options": object}. Options:
 *    mode="similarity"|"distance"|"detail" (default "similarity");
 *    sub_cost=1..4 (default 1); tail_weight=1.0..4.0 (default 1.0, cost
 *    multiplier for any edit touching the last unit of either sequence);
 *    normalize="none"|"nfc"|"nfd"|"nfkc"|"nfkd" (default "none");
 *    max_len=1..512 (default 128). Units <=64 code points.
 * 3. Response: similarity mode is the float 1-min(d,D)/D with
 *    D=max(n,m,1)*max(sub_cost,tail_weight) (baseline is 1-d/max(n,m) when
 *    all options are default, with 1.0 for two empty tails); distance mode is
 *    the numeric edit distance; detail mode is {"distance":num,
 *    "similarity":float,"operations":[...],"substitutions":int,
 *    "insertions":int,"deletions":int,"max_length":int}, with operation
 *    tuples as documented in mulib-meter.h.
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: full DP matrix; insertion/deletion cost 1, substitution cost
 *    sub_cost (0 for equal tokens), each multiplied by tail_weight when the
 *    operation involves the final index of either sequence. Token equality
 *    is exact after optional Unicode normalization; no vowel-feature or
 *    stress model. O(n*m) time and O(n*m) numbers bounded by (max_len+1)^2
 *    <= 263169 cells; results are finite because costs are bounded and
 *    lengths are capped. Alignment ties prefer match/substitute, delete,
 *    then insert; no randomness.
 * 7. Simplification: replaces rapidfuzz normalized Levenshtein distance with
 *    a documented pure-Python recurrence (rapidfuzz uses cost 1 for
 *    substitution and max(n,m) normalization); tail weighting and the
 *    configurable substitution cost are extensions, not rapidfuzz
 *    equivalents. No pronunciation lexicon or phonetic feature weights.
 */
static inline int mulib_slant_rhyme_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_len\", 128, 1, 512)\n    mode = choice_opt(o, \"mode\", \"similarity\", (\"similarity\", \"distance\", \"detail\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    sub = int_opt(o, \"sub_cost\", 1, 1, 4)\n    tail = num_opt(o, \"tail_weight\", 1.0, 1.0, 4.0)\n    a = unit_seq(r, \"left\", cap, nfc, allow_int=True)\n    b = unit_seq(r, \"right\", cap, nfc, allow_int=True)\n    d = edit_table(a, b, sub, tail)\n    dist = d[len(a)][len(b)]\n    denom = max(len(a), len(b), 1)*max(float(sub), tail)\n    sim = 1.0 - min(float(dist), denom)/denom\n    if mode == \"distance\": return dist\n    if mode == \"similarity\": return sim\n    ops = align_ops(a, b, d, sub, tail)\n    return {\"distance\": dist, \"similarity\": sim, \"operations\": ops,\n            \"substitutions\": sum(1 for p in ops if p[0] == \"substitute\"),\n            \"insertions\": sum(1 for p in ops if p[0] == \"insert\"),\n            \"deletions\": sum(1 for p in ops if p[0] == \"delete\"),\n            \"max_length\": max(len(a), len(b))}\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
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
