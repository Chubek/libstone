#ifndef MULIB_PROSODY_H
#define MULIB_PROSODY_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-prosody: extract, group and contour-analyse request-supplied
 * syllable stress and weight features.
 * 1. Purpose: report the stress/weight contour of a supplied syllable
 *    sequence and optionally group it into metrical feet.
 * 2. Request: {"syllables": [{"stress":scalar,"weight":scalar},...],
 *    optional "options": object}. Stress/weight are finite JSON scalars
 *    (strings <=64 code points, ints, floats, bools). Options:
 *    mode="summary"|"feet"|"contour" (default "summary" = baseline);
 *    foot="trochee"|"iamb"|"spondee"|"pyrrhic" (default "trochee");
 *    foot_size=2..4 (default 2); weight_bonus=0.0..2.0 (default 0.0, added
 *    to a heavy syllable's level in contour mode);
 *    normalize="none"|"nfc"|"nfd"|"nfkc"|"nfkd" (default "none");
 *    max_syllables=1..2048 (default 512).
 * 3. Response: summary {"stresses":[...],"weights":[...]} (baseline);
 *    feet {"feet":[{"start":int,"length":int,"stresses":[int,...],
 *    "match":bool},...],"matched":int,"total":int,"score":float};
 *    contour {"levels":[float,...],"contour":["rise"|"fall"|"level",...],
 *    "peaks":[int,...]}.
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: stress maps to level 0/1/2 (ints 0/1/2, "S"/"s"/U+02C8=1,
 *    "W"/"w"/"U"/"u"/"0"=0, U+02CC/ "2"=2); weight maps to 0=light,
 *    1=heavy (0/1, "L"/"l"/"light"/"short"=0, "H"/"h"/"heavy"/"long"/
 *    U+02D0=1). Feet partition the level sequence into consecutive
 *    foot_size groups and compare with the foot pattern repeated/truncated to
 *    size; contour level = stress level + weight_bonus*weight level, with
 *    1e-12 epsilon for direction classification. O(N) time and O(N) space,
 *    N <= max_syllables <= 2048. No DP table, no randomness, finite floats.
 * 7. Simplification: stress and weight are caller-supplied categorical
 *    features, not derived from audio, text or a lexicon; feet are naive
 *    non-overlapping groups with no elision, substitution, caesura or
 *    promotion rules, and the last partial foot never matches.
 */
static inline int mulib_prosody_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_syllables\", 512, 1, 2048)\n    mode = choice_opt(o, \"mode\", \"summary\", (\"summary\", \"feet\", \"contour\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    foot = choice_opt(o, \"foot\", \"trochee\", (\"trochee\", \"iamb\", \"spondee\", \"pyrrhic\"))\n    size = int_opt(o, \"foot_size\", 2, 2, 4)\n    bonus = num_opt(o, \"weight_bonus\", 0.0, 0.0, 2.0)\n    if \"syllables\" not in r: fail(\"missing field: syllables\")\n    ss = r[\"syllables\"]\n    if not isinstance(ss, list) or len(ss) > cap: fail(\"invalid field: syllables\")\n    st, wt = [], []\n    for s in ss:\n        if not isinstance(s, dict) or \"stress\" not in s or \"weight\" not in s:\n            fail(\"syllable needs stress and weight\")\n        x, y = s[\"stress\"], s[\"weight\"]\n        for v in (x, y):\n            if not (isinstance(v, (str, int, float)) and\n                    (not isinstance(v, float) or (v == v and abs(v) != float(\"inf\")))):\n                fail(\"stress/weight must be finite scalars\")\n            if isinstance(v, str) and len(v) > 64: fail(\"stress/weight string too long\")\n        st.append(norm_str(x, nfc) if isinstance(x, str) else x)\n        wt.append(norm_str(y, nfc) if isinstance(y, str) else y)\n    if mode == \"summary\": return {\"stresses\": st, \"weights\": wt}\n    SL = {0:0, 1:1, 2:2, \"0\":0, \"1\":1, \"2\":2, \"S\":1, \"s\":1, \"W\":0, \"w\":0,\n          \"U\":0, \"u\":0, \"\\u02c8\":1, \"\\u02cc\":2}\n    WL = {0:0, 1:1, \"0\":0, \"1\":1, \"L\":0, \"l\":0, \"H\":1, \"h\":1,\n          \"light\":0, \"heavy\":1, \"short\":0, \"long\":1, \"\\u02d0\":1}\n    def level(v):\n        if type(v) is bool: return 1 if v else 0\n        if v not in SL: fail(\"unrecognized stress value\")\n        return SL[v]\n    def heavy(v):\n        if type(v) is bool: return 1 if v else 0\n        if v not in WL: fail(\"unrecognized weight value\")\n        return WL[v]\n    lv = [level(v) for v in st]\n    hv = [heavy(v) for v in wt]\n    if mode == \"feet\":\n        if foot == \"trochee\": expect = [1, 0]\n        elif foot == \"iamb\": expect = [0, 1]\n        elif foot == \"spondee\": expect = [1, 1]\n        else: expect = [0, 0]\n        pat = (expect + [0]*size)[:size]\n        feet, hits = [], 0\n        for k in range(0, len(lv), size):\n            got = lv[k:k+size]\n            ok = len(got) == size and all(g == p for g, p in zip(got, pat))\n            if ok: hits += 1\n            feet.append({\"start\": k, \"length\": len(got), \"stresses\": got,\n",
        "                         \"match\": bool(ok)})\n        return {\"feet\": feet, \"matched\": hits, \"total\": len(feet),\n                \"score\": (hits/len(feet)) if feet else 0.0}\n    vals = [float(x) + bonus*w for x, w in zip(lv, hv)]\n    dirs = []\n    for k in range(1, len(vals)):\n        delta = vals[k] - vals[k-1]\n        dirs.append(\"rise\" if delta > 1e-12 else (\"fall\" if delta < -1e-12 else \"level\"))\n    peaks = [k for k in range(len(vals))\n             if (k == 0 or vals[k] > vals[k-1]) and (k+1 == len(vals) or vals[k] > vals[k+1])]\n    return {\"levels\": vals, \"contour\": dirs, \"peaks\": peaks}\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
        NULL
    };
    char program[7168];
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
