#ifndef MULIB_STRESS_H
#define MULIB_STRESS_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-stress: read stress digits from ARPAbet-style phones and optionally
 * group them into onset/nucleus/coda syllables.
 * 1. Purpose: extract stress values and syllable structure from a
 *    request-supplied phone sequence.
 * 2. Request: {"phones": [string,...], optional "options": object}. Phones
 *    are nonempty strings <=64 code points. Options:
 *    mode="digits"|"labels"|"syllables" (default "digits");
 *    ipa_marks=false|true (default false; recognize leading U+02C8 as
 *    primary stress 1 and U+02CC as secondary stress 2);
 *    onset_max=0..4 (default 2, maximum consonants assigned to an onset);
 *    normalize="none"|"nfc"|"nfd"|"nfkc"|"nfkd" (default "none");
 *    max_phones=1..4096 (default 1024).
 * 3. Response: digits mode [int,...] of trailing 0/1/2 digits (baseline);
 *    labels mode [{"index":int,"phone":str,"base":str,"stress":int},...]
 *    in sequence order (index is the ordinal among recognized nuclei); syllables mode {"syllables":[{"onset":[str,...],
 *    "nucleus":str,"coda":[str,...],"stress":int},...],"count":int,
 *    "extraneous":[str,...]} (extraneous is nonempty only with no nucleus).
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: a trailing 0/1/2 marks a vowel nucleus (0=unstressed,
 *    1=primary, 2=secondary); base is the phone minus that digit. Consonants
 *    between nuclei are split by maximal-onset with a cap: the last
 *    min(onset_max, count) become the next onset and the rest the previous
 *    coda; leading consonants form the first onset, trailing consonants the
 *    last coda. O(N) time and O(N) space with N <= max_phones <= 4096;
 *    no DP. No randomness; finite integer results.
 * 7. Simplification: no pronunciation lexicon, no phonotactic legality or
 *    sonority check, no diphthong merging, no stress shifting; ipa_marks
 *    treats a leading stress mark as a property of that one phone, and an
 *    empty base is allowed rather than rejected.
 */
static inline int mulib_stress_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_phones\", 1024, 1, 4096)\n    mode = choice_opt(o, \"mode\", \"digits\", (\"digits\", \"labels\", \"syllables\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    ipa = bool_opt(o, \"ipa_marks\", False)\n    onset_max = int_opt(o, \"onset_max\", 2, 0, 4)\n    if \"phones\" not in r: fail(\"missing field: phones\")\n    phones = r[\"phones\"]\n    if not isinstance(phones, list) or len(phones) > cap:\n        fail(\"phones must be a list of at most \" + str(cap) + \" strings\")\n    out = []\n    for p in phones:\n        if not isinstance(p, str) or not p or len(p) > 64:\n            fail(\"phone must be a nonempty short string\")\n        q = norm_str(p, nfc)\n        d, base = None, q\n        if q and q[-1] in \"012\":\n            d, base = int(q[-1]), q[:-1]\n        elif ipa and q and q[0] in \"\\u02c8\\u02cc\":\n            d, base = (1 if q[0] == \"\\u02c8\" else 2), q[1:]\n        if d is not None:\n            out.append((len(out), q, base, d))\n    if mode == \"digits\": return [x[3] for x in out]\n    if mode == \"labels\":\n        return [{\"index\": k, \"phone\": q, \"base\": base, \"stress\": d}\n                for k, q, base, d in out]\n    rec_by_phone = {}\n    for k, q, base, d in out: rec_by_phone[q] = (base, d)\n    groups, onset = [], []\n    for p in phones:\n        q = norm_str(p, nfc)\n        rec = rec_by_phone.get(q)\n        if rec is None: onset.append(q); continue\n        k = min(onset_max, len(onset))\n        if groups: groups[-1][\"coda\"] = onset[:len(onset)-k]\n        groups.append({\"onset\": onset[len(onset)-k:], \"nucleus\": rec[0],\n                       \"coda\": [], \"stress\": rec[1]})\n        onset = []\n    if groups: groups[-1][\"coda\"] = onset\n    return {\"syllables\": groups, \"count\": len(groups),\n            \"extraneous\": onset if not groups else []}\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
        NULL
    };
    char program[6144];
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
