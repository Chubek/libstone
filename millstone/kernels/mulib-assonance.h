#ifndef MULIB_ASSONANCE_H
#define MULIB_ASSONANCE_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-assonance: count repeated vowel nuclei supplied by the caller.
 * 1. Purpose: detect and quantify assonance (repeated stressed or unstressed
 *    vowel identities) in a request-supplied vowel sequence.
 * 2. Request: {"vowels": [string,...] or string (characters), optional
 *    "options": object}. Options: mode="counts"|"pairs"|"score" (default
 *    "counts"); vowel_key="exact"|"nfd_base" (default "exact", the latter
 *    strips combining marks after NFD so "e\u0301" and "e" match);
 *    normalize="none"|"nfc"|"nfd"|"nfkc"|"nfkd" (default "none");
 *    min_count=2..4096 (default 2); max_units=1..4096 (default 1024).
 *    Units are strings <=64 code points; empty strings are ignored.
 * 3. Response: counts mode {vowel: count} for counts >= min_count (baseline);
 *    pairs mode sorted [i,j,vowel] for equal-vowel index pairs; score mode
 *    {"matching_pairs":int,"total_pairs":int,"score":float}.
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: optional Unicode normalization then optional base-letter
 *    folding, Counter over exact unit strings, and sorted index-pair
 *    enumeration. Vowel identity is string identity, not an IPA feature
 *    vector: no height/backness/rounding or diphthong model is inferred.
 *    O(N) counts/score, O(N + P log P) pairs; N <= 4096, P <= 20000 else
 *    error. Deterministic sorted ties; no randomness.
 * 7. Simplification: the caller supplies the nucleus sequence; there is no
 *    hidden lexicon, no syllable parsing and no stress assignment. nfd_base
 *    deliberately conflates diacritics with their base letters.
 */
static inline int mulib_assonance_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_units\", 1024, 1, 4096)\n    mode = choice_opt(o, \"mode\", \"counts\", (\"counts\", \"pairs\", \"score\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    vkey = choice_opt(o, \"vowel_key\", \"exact\", (\"exact\", \"nfd_base\"))\n    minimum = int_opt(o, \"min_count\", 2, 2, 4096)\n    units = unit_seq(r, \"vowels\", cap, nfc)\n    if vkey == \"nfd_base\":\n        units = [\"\".join(c for c in unicodedata.normalize(\"NFD\", u)\n                         if not unicodedata.combining(c)) for u in units]\n    counts = Counter(u for u in units if u)\n    if mode == \"counts\":\n        return dict(sorted((u, c) for u, c in counts.items() if c >= minimum))\n    pairs = sum(c*(c-1)//2 for c in counts.values())\n    if pairs > 20000: fail(\"too many matching pairs\")\n    matches = []\n    for u in sorted(counts):\n        ix = [i for i, x in enumerate(units) if x == u]\n        for k in range(len(ix)):\n            for l in range(k+1, len(ix)):\n                matches.append([ix[k], ix[l], u])\n    matches.sort(key=lambda p: (p[0], p[1]))\n    if mode == \"pairs\": return matches\n    total = len(units)*(len(units)-1)//2\n    return {\"matching_pairs\": len(matches), \"total_pairs\": total,\n            \"score\": (len(matches)/total) if total else 0.0}\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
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
