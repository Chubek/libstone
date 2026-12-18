#ifndef MULIB_LANGID_H
#define MULIB_LANGID_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: character n-gram naive-Bayes language identification over
 *    request-supplied language profiles.
 * 2. Request: {"text":str (non-empty, <=max_chars), optional "profiles":
 *    {lang:{"ngrams":{gram:float}|[[gram,float],...],"prior":float}}}, optional
 *    "params":{"mode":"classify"|"rank" (default classify), "n":int 1..4 (3),
 *    "top_k":int 1..64 (5), "length_normalize":bool(false), "lowercase":bool(true),
 *    "max_chars":int 1..20000 (20000), "max_profiles":int 1..64 (32),
 *    "max_ngrams":int 1..8192 (4096)}. Weights and priors finite in [-1e6,1e6].
 * 3. Response: classify -> [lang, score] (langid.classify-compatible 2-element
 *    shape; ["und",0.0] when no profiles are supplied); rank -> {"language":str,
 *    "score":float,"scores":{lang:float},"ranking":[[lang,float]],"ngrams":int}.
 * 4. Errors: bad/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False); internal exceptions use
 *    the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: sliding character n-grams over the (optionally lowercased) text,
 *    score(lang)=prior + sum_g count(g)*weight[lang][g] in the log domain; optional
 *    division by n-gram count. Unknown n-grams contribute zero (no smoothing).
 *    Ties are broken by lexicographically smallest language code. O(|text|*n +
 *    |profiles|*|ngrams|) time and O(|profiles|*|ngrams|) space; caps above. No RNG.
 * 7. Simplifications: additive log-score profiles supplied in the request, not
 *    langid.py's trained NB parameters; no byte/Unicode normalisation beyond
 *    lowercasing, no script detection, no confidence calibration (the score is a
 *    raw log score, not a probability), no hidden training data or model files.
 */
static inline int mulib_langid_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"classify\"), \"params.mode\", 32)\n"
        "    if mode not in (\"classify\", \"rank\"): die(\"params.mode unsupported\")\n"
        "    n = integ(p.get(\"n\", 3), \"params.n\", 1, 4)\n"
        "    top_k = integ(p.get(\"top_k\", 5), \"params.top_k\", 1, 64)\n"
        "    mc = integ(p.get(\"max_chars\", 20000), \"params.max_chars\", 1, 20000)\n"
        "    mp = integ(p.get(\"max_profiles\", 32), \"params.max_profiles\", 1, 64)\n"
        "    mg = integ(p.get(\"max_ngrams\", 4096), \"params.max_ngrams\", 1, 8192)\n"
        "    norm = p.get(\"length_normalize\", False)\n"
        "    lc = p.get(\"lowercase\", True)\n"
        "    if not isinstance(norm, bool) or not isinstance(lc, bool): die(\"params flags must be bool\")\n"
        "    s = text(r[\"text\"] if \"text\" in r else die(\"missing text\"), \"text\", mc)\n"
        "    if not s: die(\"text must be non-empty\")\n"
        "    s = s.lower() if lc else s\n"
        "    pr = obj(r.get(\"profiles\", {}), \"profiles\")\n"
        "    langs = sorted(pr)\n"
        "    if len(langs) > mp: die(\"profiles too many\")\n"
        "    profiles = {}\n"
        "    for lang in langs:\n"
        "        text(lang, \"language code\", 64)\n"
        "        e = obj(pr[lang], \"profiles[\" + lang + \"]\")\n"
        "        grams = e.get(\"ngrams\", {})\n"
        "        if isinstance(grams, list):\n"
        "            grams = seq(grams, \"ngrams\", mg)\n"
        "            row = {}\n"
        "            for g in grams:\n"
        "                g = seq(g, \"ngram entry\", 2)\n"
        "                if len(g) != 2: die(\"ngram entry must be [gram,weight]\")\n";
    static const char p1[] =
        "                row[text(g[0], \"ngram\", 8)] = num(g[1], \"ngram weight\", -1e6, 1e6)\n"
        "        else:\n"
        "            row = obj(grams, \"ngrams\")\n"
        "            if len(row) > mg: die(\"ngrams too many\")\n"
        "            row = {text(k, \"ngram\", 8): num(v, \"ngram weight\", -1e6, 1e6) for k, v in sorted(row.items())}\n"
        "        if len(row) > mg: die(\"ngrams too many\")\n"
        "        profiles[lang] = (num(e.get(\"prior\", 0.0), \"prior\", -1e6, 1e6), row)\n"
        "    cnt = {}\n"
        "    grams = [s[i:i + n] for i in range(0, max(0, len(s) - n + 1))]\n"
        "    for g in grams: cnt[g] = cnt.get(g, 0) + 1\n"
        "    scale = float(len(grams)) if (norm and grams) else 1.0\n"
        "    scores = {}\n"
        "    for lang in langs:\n"
        "        prior, row = profiles[lang]\n"
        "        sc = prior + sum(c * row.get(g, 0.0) for g, c in sorted(cnt.items()))\n"
        "        scores[lang] = sc / scale\n"
        "    ranking = sorted(((lang, scores[lang]) for lang in langs), key=lambda x: (-x[1], x[0]))\n"
        "    if mode == \"classify\":\n"
        "        emit(list(ranking[0]) if ranking else [\"und\", 0.0])\n"
        "    else:\n"
        "        emit({\"language\": (ranking[0][0] if ranking else \"und\"),\n"
        "              \"score\": (ranking[0][1] if ranking else 0.0),\n"
        "              \"scores\": scores, \"ranking\": [list(x) for x in ranking[:top_k]],\n"
        "              \"ngrams\": len(grams)})\n"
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
