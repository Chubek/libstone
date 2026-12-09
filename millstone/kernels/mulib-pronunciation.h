#ifndef MULIB_PRONUNCIATION_H
#define MULIB_PRONUNCIATION_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: pronunciation lexicon lookup plus weighted edit-distance nearest-word
 *    search and supplied-weight ranking.
 * 2. Request: {"lexicon":{word:[pronunciations]}, "word":str (non-empty, <=256)}.
 *    Each pronunciation is a str or a [phone str] list (<=64 phones, <=64 chars each);
 *    <=max_alternatives per word. Optional "params":{"mode":"lookup"|"nearest"|
 *    "rank" (default lookup), "case_sensitive":bool(true), "sort":bool(false),
 *    "weights":{json_pronunciation:float} (for rank, default 0),
 *    "costs":{"insert","delete","substitute"}=floats>=0 (1.0), "max_distance":int
 *    0..64 (4), "top_k":int 1..64 (3), "max_lexicon":int 1..8192 (1024),
 *    "max_alternatives":int 1..64 (16), "max_cells":int 1..1000000 (250000)}.
 * 3. Response: lookup -> [pronunciations] (baseline shape, [] for unknown word);
 *    rank -> {"word","pronunciations":[...],"scores":{json_pronunciation:float}};
 *    nearest -> {"word","pronunciations":[...],"distance":float|null,
 *    "candidates":[{"word","distance","pronunciations"}]}.
 * 4. Errors: bad/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False); internal exceptions use
 *    the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: lookup is O(|word|) hashing (or O(|lexicon|) case-insensitive scan);
 *    nearest runs a (|word|+1)x(|key|+1) weighted Levenshtein DP for each lexicon
 *    key with additive finite costs (no log domain, no probabilities), ranking by
 *    (distance,key) and taking top_k under max_distance. sort/rank order by canonical
 *    JSON string, then (-weight,string); no RNG. O(sum (|word|*|key|)) time,
 *    bounded by max_cells DP cells and the caps above.
 * 7. Simplifications: no CMUdict/phonemizer/G2P model, no phoneme-level weighted
 *    alignment or phonological rules (costs are character-level scalars), no
 *    pronunciation probabilities unless the request supplies weights; no hidden
 *    lexicon or training data.
 */
static inline int mulib_pronunciation_run(int input, int output)
{
    static const char p0[] =
        "import json, sys, math\n"
        "def die(m):\n"
        "    sys.stdout.write(json.dumps({\"error\":m},allow_nan=False))\n"
        "    sys.exit(2)\n"
        "def text(x,m,cap):\n"
        "    if not isinstance(x,str): die(m+\" must be string\")\n"
        "    if len(x)>cap: die(m+\" too long\")\n"
        "    return x\n"
        "def seq(x,m,cap):\n"
        "    if not isinstance(x,list): die(m+\" must be list\")\n"
        "    if len(x)>cap: die(m+\" too long\")\n"
        "    return x\n"
        "def obj(x,m):\n"
        "    if not isinstance(x,dict): die(m+\" must be object\")\n"
        "    return x\n"
        "def num(x,m,lo=-1e300,hi=1e300):\n"
        "    if isinstance(x,bool) or not isinstance(x,(int,float)) or not math.isfinite(float(x)): die(m+\" must be finite number\")\n"
        "    v=float(x)\n"
        "    if v<lo or v>hi: die(m+\" out of range\")\n"
        "    return v\n"
        "def integ(x,m,lo,hi):\n"
        "    v=num(x,m,lo,hi)\n"
        "    if v!=int(v): die(m+\" must be integer\")\n"
        "    return int(v)\n"
        "def strs(x,m,cap,slen=256):\n"
        "    x=seq(x,m,cap)\n"
        "    for i,v in enumerate(x): text(v,m+\"[\"+str(i)+\"]\",slen)\n"
        "    return x\n"
        "def emit(v):\n"
        "    json.dump(v,sys.stdout,allow_nan=False,ensure_ascii=False,sort_keys=True,default=lambda x:x.item())\n"
        "def lse(a):\n"
        "    if not a: return float(\"-inf\")\n"
        "    b=max(a)\n"
        "    if b==float(\"-inf\"): return b\n"
        "    return b+math.log(sum(math.exp(x-b) for x in a))\n"
        "def run():\n"
        "    r = obj(json.load(sys.stdin), \"request\")\n"
        "    p = obj(r.get(\"params\", {}), \"params\")\n"
        "    mode = text(p.get(\"mode\", \"lookup\"), \"params.mode\", 32)\n"
        "    if mode not in (\"lookup\", \"nearest\", \"rank\"): die(\"params.mode unsupported\")\n"
        "    cs = p.get(\"case_sensitive\", True)\n"
        "    if not isinstance(cs, bool): die(\"params.case_sensitive must be bool\")\n"
        "    sortout = p.get(\"sort\", False)\n"
        "    if not isinstance(sortout, bool): die(\"params.sort must be bool\")\n"
        "    ml = integ(p.get(\"max_lexicon\", 1024), \"params.max_lexicon\", 1, 8192)\n"
        "    malt = integ(p.get(\"max_alternatives\", 16), \"params.max_alternatives\", 1, 64)\n"
        "    top_k = integ(p.get(\"top_k\", 3), \"params.top_k\", 1, 64)\n"
        "    md = integ(p.get(\"max_distance\", 4), \"params.max_distance\", 0, 64)\n"
        "    mcells = integ(p.get(\"max_cells\", 250000), \"params.max_cells\", 1, 1000000)\n"
        "    word = text(r[\"word\"] if \"word\" in r else die(\"missing word\"), \"word\", 256)\n"
        "    if not word: die(\"word must be non-empty\")\n"
        "    lex = obj(r[\"lexicon\"] if \"lexicon\" in r else die(\"missing lexicon\"), \"lexicon\")\n"
        "    if len(lex) > ml: die(\"lexicon too large\")\n"
        "    L = {}\n"
        "    for w in sorted(lex):\n"
        "        text(w, \"lexicon key\", 256)\n"
        "        alts = seq(lex[w], \"lexicon[\" + w + \"]\", malt)\n"
        "        out = []\n"
        "        for a in alts:\n"
        "            if isinstance(a, str): out.append(text(a, \"pronunciation\", 256))\n"
        "            else: out.append(strs(a, \"pronunciation\", 64, 64))\n"
        "        L[w] = out\n"
        "    key = word if cs else word.lower()\n"
        "    lookup = L.get(key, [])\n";
    static const char p1[] =
        "    if not cs:\n"
        "        for w in sorted(L):\n"
        "            if w.lower() == key: lookup = L[w]; break\n"
        "    def canon(a): return json.dumps(a, ensure_ascii=False, sort_keys=True)\n"
        "    if sortout: lookup = sorted(lookup, key=canon)\n"
        "    if mode == \"lookup\":\n"
        "        emit(lookup)\n"
        "    elif mode == \"rank\":\n"
        "        weights = obj(p.get(\"weights\", {}), \"params.weights\")\n"
        "        sc = {}\n"
        "        for a in lookup:\n"
        "            k = canon(a)\n"
        "            sc[k] = num(weights.get(k, 0.0), \"weight\", -1e6, 1e6)\n"
        "        order = sorted(lookup, key=lambda a: (-sc[canon(a)], canon(a)))\n"
        "        emit({\"word\": word, \"pronunciations\": order, \"scores\": sc})\n"
        "    else:\n"
        "        costs = obj(p.get(\"costs\", {}), \"params.costs\")\n"
        "        ci = num(costs.get(\"insert\", 1.0), \"insert\", 0.0, 1e6)\n"
        "        cd = num(costs.get(\"delete\", 1.0), \"delete\", 0.0, 1e6)\n"
        "        csub = num(costs.get(\"substitute\", 1.0), \"substitute\", 0.0, 1e6)\n"
        "        q = key if cs else word.lower()\n"
        "        cells = 0\n"
        "        cand = []\n"
        "        for w in sorted(L):\n"
        "            t = w if cs else w.lower()\n"
        "            cells += (len(q) + 1) * (len(t) + 1)\n"
        "            if cells > mcells: die(\"nearest DP too large\")\n"
        "            D = [[0.0] * (len(t) + 1) for _ in range(len(q) + 1)]\n"
        "            for i in range(1, len(q) + 1): D[i][0] = D[i - 1][0] + cd\n"
        "            for j in range(1, len(t) + 1): D[0][j] = D[0][j - 1] + ci\n"
        "            for i in range(1, len(q) + 1):\n"
        "                for j in range(1, len(t) + 1):\n"
        "                    D[i][j] = min(D[i - 1][j - 1] + (0.0 if q[i - 1] == t[j - 1] else csub),\n"
        "                                  D[i - 1][j] + cd, D[i][j - 1] + ci)\n"
        "            d = D[len(q)][len(t)]\n"
        "            if d <= md: cand.append((d, w, L[w]))\n"
        "        cand.sort(key=lambda x: (x[0], x[1]))\n"
        "        emit({\"word\": word, \"pronunciations\": lookup,\n"
        "              \"distance\": (cand[0][0] if cand else None),\n"
        "              \"candidates\": [{\"word\": w, \"distance\": d, \"pronunciations\": a}\n"
        "                             for d, w, a in cand[:top_k]]})\n"
        "try:\n"
        "    run()\n"
        "except SystemExit:\n"
        "    raise\n"
        "except BaseException as e:\n"
        "    die(\"invalid request: \" + type(e).__name__)\n";
    char program[16384];
    const char *const parts[] = {p0,p1};
    size_t used = 0, k, n;
    if (input < 3 || output < 3 || input == output) return EINVAL;
    for (k = 0; k < sizeof(parts) / sizeof(parts[0]); k++) {
        n = strlen(parts[k]);
        if (n >= sizeof(program) - used) return EINVAL;
        memcpy(program + used, parts[k], n);
        used += n;
    }
    program[used] = '\0';
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
