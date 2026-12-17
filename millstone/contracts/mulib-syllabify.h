#ifndef MULIB_SYLLABIFY_H
#define MULIB_SYLLABIFY_H
#include <errno.h>
#include <string.h>
#include "mulib-nlp-process.h"

/* mulib-syllabify: sonority-driven, request-supplied syllabification of a
 * character sequence.
 * 1. Purpose: split a caller-supplied word into syllables using a caller-
 *    supplied vowel set and sonority hierarchy.
 * 2. Request: {"word":string (1..max_word_len characters), "vowels":string
 *    (characters treated as nuclei), "sonority":[string,...] ordered
 *    character groups, highest sonority first, optional "options": object}.
 *    Options: mode="tokens"|"parts" (default "tokens"); onset_max=0..4
 *    (default 2); vowel_key="exact"|"nfd_base" (default "exact", the latter
 *    strips combining marks after NFD everywhere); normalize="none"|"nfc"|
 *    "nfd"|"nfkc"|"nfkd" (default "none"); max_word_len=1..1024 (default
 *    256). At most 64 sonority groups of <=256 characters each.
 * 3. Response: tokens mode is a list of syllable strings covering the word
 *    in order (baseline shape); parts mode is [{"onset":str,
 *    "nucleus":str,"coda":str,"text":str},...].
 * 4. Errors: invalid request emits exactly {"error":"..."} and exits 2;
 *    success exits 0 with strict JSON; C preflight returns EINVAL for
 *    descriptors <3 or equal. Internal exceptions use the same error object.
 * 5. Dependencies: Python stdlib (json, sys, unicodedata, collections);
 *    POSIX batch backend mulib_nlp_process with "python3 -c".
 * 6. Algorithm: each vowel character is one nucleus. For consonants in a
 *    gap, the longest suffix of length <= onset_max whose sonority ranks
 *    strictly rise toward the next vowel becomes the next onset (sonority
 *    sequencing principle); the rest is the previous coda. Rank of a
 *    character is minus its first sonority-group index, unknown characters
 *    rank -len(sonority)-1. O(L + V*onset_max^2) time, O(L) space,
 *    L <= max_word_len <= 1024, at most 64 groups. No DP, no randomness.
 * 7. Simplification: replaces nltk SyllableTokenizer with an explicit
 *    character-level rule: one nucleus per vowel character, no diphthongs,
 *    no vowel coalescence, no language-specific phonotactics, no
 *    pronunciation lexicon, and no affix or orthographic heuristics.
 *    Vowel and sonority knowledge must come from the request.
 */
static inline int mulib_syllabify_run(int input, int output)
{
    static const char *const chunks[] = {
        "import json, sys, unicodedata\nfrom collections import Counter\n\ndef fail(m):\n    json.dump({\"error\": m}, sys.stdout, allow_nan=False,\n              default=lambda x: x.item())\n    sys.exit(2)\n\ndef opt_obj(r):\n    o = r.get(\"options\", {})\n    if not isinstance(o, dict): fail(\"options must be an object\")\n    return o\n\ndef int_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) is not int or v < lo or v > hi: fail(\"invalid option: \" + k)\n    return v\n\ndef num_opt(o, k, d, lo, hi):\n    v = o.get(k, d)\n    if type(v) not in (int, float) or not (lo <= v <= hi):\n        fail(\"invalid option: \" + k)\n    return float(v)\n\ndef choice_opt(o, k, d, choices):\n    v = o.get(k, d)\n    if not isinstance(v, str) or v not in choices: fail(\"invalid option: \" + k)\n    return v\n\ndef bool_opt(o, k, d):\n    v = o.get(k, d)\n    if type(v) is not bool: fail(\"invalid option: \" + k)\n    return v\n\nNORM = (\"none\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\ndef norm_str(s, mode):\n    return unicodedata.normalize(mode.upper(), s) if mode != \"none\" else s\n\ndef unit_seq(r, k, cap, mode, allow_int=False):\n    if k not in r: fail(\"missing field: \" + k)\n    v = r[k]\n    if isinstance(v, str): v = list(v)\n    if not isinstance(v, list) or len(v) > cap: fail(\"invalid field: \" + k)\n    out = []\n    for x in v:\n        if isinstance(x, str):\n            if len(x) > 64: fail(\"unit too long: \" + k)\n            out.append(norm_str(x, mode))\n        elif allow_int and type(x) is int:\n            out.append(x)\n        else:\n            fail(\"unit must be a short string: \" + k)\n    return out\n\ndef edit_table(a, b, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    d = [[0]*(m+1) for _ in range(n+1)]\n    for j in range(1, m+1):\n        d[0][j] = d[0][j-1] + (tail_weight if j == m else 1)\n    for i in range(1, n+1):\n        d[i][0] = d[i-1][0] + (tail_weight if i == n else 1)\n    for i in range(1, n+1):\n        for j in range(1, m+1):\n            w = tail_weight if (i == n or j == m) else 1\n            sub = d[i-1][j-1] + (0 if a[i-1] == b[j-1] else sub_cost*w)\n            dele = d[i-1][j] + (tail_weight if i == n else 1)\n            ins = d[i][j-1] + (tail_weight if j == m else 1)\n            d[i][j] = min(sub, dele, ins)\n    return d\n\ndef align_ops(a, b, d, sub_cost, tail_weight=1):\n    n, m = len(a), len(b)\n    i, j, ops, eps = n, m, [], 1e-9\n    while i > 0 or j > 0:\n        if i > 0 and j > 0:\n            w = tail_weight if (i == n or j == m) else 1\n            cost = 0 if a[i-1] == b[j-1] else sub_cost*w\n            if abs(d[i][j] - (d[i-1][j-1] + cost)) <= eps:\n                ops.append([\"match\", i-1, j-1] if a[i-1] == b[j-1]\n                           else [\"substitute\", i-1, j-1])\n                i -= 1; j -= 1; continue\n        if i > 0 and abs(d[i][j] - (d[i-1][j] + (tail_weight if i == n else 1))) <= eps:\n            ops.append([\"delete\", i-1]); i -= 1; continue\n",
        "        if j > 0 and abs(d[i][j] - (d[i][j-1] + (tail_weight if j == m else 1))) <= eps:\n            ops.append([\"insert\", j-1]); j -= 1; continue\n        fail(\"alignment failure\")\n    ops.reverse()\n    return ops\n\ndef run():\n    try:\n        r = json.load(sys.stdin)\n    except Exception:\n        fail(\"invalid JSON request\")\n    if not isinstance(r, dict): fail(\"request must be an object\")\n    o = opt_obj(r)\n    cap = int_opt(o, \"max_word_len\", 256, 1, 1024)\n    mode = choice_opt(o, \"mode\", \"tokens\", (\"tokens\", \"parts\"))\n    nfc = choice_opt(o, \"normalize\", \"none\", NORM)\n    vowel_key = choice_opt(o, \"vowel_key\", \"exact\", (\"exact\", \"nfd_base\"))\n    onset_max = int_opt(o, \"onset_max\", 2, 0, 4)\n    for k in (\"word\", \"vowels\", \"sonority\"):\n        if k not in r: fail(\"missing field: \" + k)\n    word, vowels, son = r[\"word\"], r[\"vowels\"], r[\"sonority\"]\n    if not isinstance(word, str) or not word or len(word) > cap:\n        fail(\"word must be a nonempty string of at most \" + str(cap) + \" characters\")\n    if not isinstance(vowels, str) or len(vowels) > 256:\n        fail(\"vowels must be a short string\")\n    if (not isinstance(son, list) or not son or len(son) > 64 or\n            any(not isinstance(g, str) or not g or len(g) > 256 for g in son)):\n        fail(\"sonority must be a nonempty list of short character-group strings\")\n    word, vowels = norm_str(word, nfc), norm_str(vowels, nfc)\n    son = [norm_str(g, nfc) for g in son]\n    if vowel_key == \"nfd_base\":\n        def fold(s):\n            return \"\".join(c for c in unicodedata.normalize(\"NFD\", s)\n                           if not unicodedata.combining(c))\n        word, vowels, son = fold(word), fold(vowels), [fold(g) for g in son]\n    vset = set(vowels)\n    groups = {}\n    for rank, g in enumerate(son):\n        for c in g:\n            if c not in groups: groups[c] = -rank\n    def sr(c): return groups.get(c, -len(son)-1)\n    nuc = [i for i, c in enumerate(word) if c in vset]\n    if not nuc:\n        return [word] if mode == \"tokens\" else [{\"onset\": word, \"nucleus\": \"\",\n                                                 \"coda\": \"\", \"text\": word}]\n    cut = []\n    for t in range(1, len(nuc)):\n        gap = word[nuc[t-1]+1:nuc[t]]\n        best = 0\n        for k in range(1, min(onset_max, len(gap))+1):\n            seg = gap[len(gap)-k:]\n            ranks = [sr(c) for c in seg] + [sr(word[nuc[t]])]\n            if all(ranks[h] < ranks[h+1] for h in range(len(ranks)-1)): best = k\n        cut.append(nuc[t] - best)\n    parts = []\n    for t, v in enumerate(nuc):\n        start = 0 if t == 0 else cut[t-1]\n        end = len(word) if t+1 == len(nuc) else cut[t]\n        parts.append([word[start:v], word[v], word[v+1:end]])\n    if mode == \"tokens\": return [\"\".join(p) for p in parts]\n    return [{\"onset\": p[0], \"nucleus\": p[1], \"coda\": p[2], \"text\": \"\".join(p)}\n",
        "            for p in parts]\n\ntry:\n    result = run()\nexcept SystemExit:\n    raise\nexcept Exception:\n    fail(\"internal error\")\njson.dump(result, sys.stdout, allow_nan=False, default=lambda x: x.item())\n",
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
