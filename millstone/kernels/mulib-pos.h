#ifndef MULIB_POS_H
#define MULIB_POS_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: HMM-style Viterbi/forward POS tagging over request-supplied emission
 *    and transition log weights.
 * 2. Request: {"model":object (or JSON string of that object), "text":str}
 *    (non-empty after whitespace split, <=max_tokens words, <=200000 chars).
 *    model: {"tags":[str], "emission":{word:{tag:float}}, "transition":
 *    {prev:{tag:float}}, "start":{tag:float}, "end":{tag:float},
 *    "lexicon":{word:[tag]} (optional candidate restriction),
 *    "default_emission":float(0), "default_transition":float(0)}.
 *    Optional "params":{"mode":"viterbi"|"forward" (default viterbi),
 *    "beam":int 0..128 states/position (0=off), "lowercase":bool(false),
 *    "max_tokens":int 1..1024 (512), "max_tags":int 1..128 (64)}.
 *    Caps: <=8192 emission words, weights finite in [-1e6,1e6].
 * 3. Response: viterbi -> [tag str] (baseline); forward -> {"tags":[str],
 *    "log_likelihood":float|null,"marginals":[{tag:float}]}.
 * 4. Errors: bad/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False); internal exceptions use
 *    the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: log-domain additive scores V[i][t]=emission(word_i,t)+
 *    max_a(V[i-1][a]+T[a][t]+start), with backpointers; forward mode uses
 *    forward/backward dynamic programming with stable logsumexp. Charts are
 *    position-major, half-open position indices 0..n. Ties: tags sorted, first
 *    strictly better path wins; beam keeps (-score,tag)-smallest states.
 *    O(n*|T|^2) time, O(n*|T|) space; n<=max_tokens, |T|<=max_tags. No RNG.
 * 7. Simplifications: whitespace tokenisation instead of spaCy's tokenizer,
 *    whitespace-separated unknown words see default_emission (no suffix smoothing),
 *    first-order transitions only, no learned classifier/averaged perceptron, no
 *    pipeline files. model is inline JSON weights, not an installed spaCy model
 *    name; no hidden training data.
 */
static inline int mulib_pos_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"viterbi\"), \"params.mode\", 32)\n"
        "    if mode not in (\"viterbi\", \"forward\"): die(\"params.mode unsupported\")\n"
        "    mt = integ(p.get(\"max_tokens\", 512), \"params.max_tokens\", 1, 1024)\n"
        "    ml = integ(p.get(\"max_tags\", 64), \"params.max_tags\", 1, 128)\n"
        "    beam = integ(p.get(\"beam\", 0), \"params.beam\", 0, 128)\n"
        "    lc = p.get(\"lowercase\", False)\n"
        "    if not isinstance(lc, bool): die(\"params.lowercase must be bool\")\n"
        "    s = text(r[\"text\"] if \"text\" in r else die(\"missing text\"), \"text\", 200000)\n"
        "    words = s.lower().split() if lc else s.split()\n"
        "    if not words: die(\"text must contain tokens\")\n"
        "    if len(words) > mt: die(\"text too many tokens\")\n"
        "    for w in words: text(w, \"token\", 256)\n"
        "    m = r[\"model\"] if \"model\" in r else die(\"missing model\")\n"
        "    if isinstance(m, str):\n"
        "        try: m = json.loads(m)\n"
        "        except Exception: die(\"model string must be inline JSON weights\")\n"
        "    m = obj(m, \"model\")\n"
        "    tags = sorted(set(strs(m[\"tags\"] if \"tags\" in m else die(\"missing model.tags\"), \"model.tags\", ml)))\n"
        "    if not tags or len(tags) > ml: die(\"model.tags invalid\")\n"
        "    em = obj(m.get(\"emission\", {}), \"model.emission\")\n"
        "    if len(em) > 8192: die(\"model.emission too large\")\n"
        "    de = num(m.get(\"default_emission\", 0.0), \"model.default_emission\", -1e6, 1e6)\n"
        "    E = {}\n"
        "    for w in sorted(em):\n"
        "        text(w, \"emission key\", 256)\n";
    static const char p1[] =
        "        row = obj(em[w], \"emission row\")\n"
        "        if len(row) > ml: die(\"emission row too large\")\n"
        "        for t in row:\n"
        "            if t not in tags: die(\"unknown emission tag\")\n"
        "        E[w] = {t: num(row.get(t, de), \"emission\", -1e6, 1e6) for t in tags}\n"
        "    tr = obj(m.get(\"transition\", {}), \"model.transition\")\n"
        "    if len(tr) > ml: die(\"model.transition too large\")\n"
        "    dt = num(m.get(\"default_transition\", 0.0), \"model.default_transition\", -1e6, 1e6)\n"
        "    T = {a: {b: dt for b in tags} for a in tags}\n"
        "    for a in sorted(tr):\n"
        "        if a not in T: die(\"unknown transition tag\")\n"
        "        row = obj(tr[a], \"transition row\")\n"
        "        for b in sorted(row):\n"
        "            if b not in T: die(\"unknown transition tag\")\n"
        "            T[a][b] = num(row[b], \"transition\", -1e6, 1e6)\n"
        "    st = obj(m.get(\"start\", {}), \"model.start\")\n"
        "    en = obj(m.get(\"end\", {}), \"model.end\")\n"
        "    for d in (st, en):\n"
        "        for t in d:\n"
        "            if t not in tags: die(\"unknown boundary tag\")\n"
        "    S = {t: num(st.get(t, 0.0), \"start\", -1e6, 1e6) for t in tags}\n"
        "    F = {t: num(en.get(t, 0.0), \"end\", -1e6, 1e6) for t in tags}\n"
        "    lex = obj(m.get(\"lexicon\", {}), \"model.lexicon\")\n"
        "    allowed = {}\n"
        "    for w in sorted(lex):\n"
        "        text(w, \"lexicon key\", 256)\n"
        "        row = set(strs(lex[w], \"lexicon row\", ml))\n"
        "        for t in row:\n"
        "            if t not in tags: die(\"unknown lexicon tag\")\n"
        "        allowed[w] = row\n"
        "    def emiss(w, t):\n"
        "        return E.get(w, {}).get(t, de)\n"
        "    def cands(w):\n"
        "        return sorted(allowed.get(w, tags))\n"
        "    def prune(row):\n"
        "        if not beam or len(row) <= beam: return row\n"
        "        return dict(sorted(row.items(), key=lambda kv: (-kv[1], kv[0]))[:beam])\n"
        "    NEG = float(\"-inf\")\n"
        "    n = len(words)\n"
        "    V, back = [], []\n"
        "    for i, w in enumerate(words):\n"
        "        cs, row, bptr = cands(w), {}, {}\n"
        "        for t in cs:\n"
        "            e = emiss(w, t)\n"
        "            if i == 0: row[t], bptr[t] = e + S[t], None\n"
        "            else:\n"
        "                best, arg = NEG, None\n"
        "                for a in sorted(V[i - 1]):\n"
        "                    cand = V[i - 1][a] + T[a][t]\n"
        "                    if cand > best: best, arg = cand, a\n"
        "                row[t], bptr[t] = best + e if best != NEG else NEG, arg\n"
        "        row = prune(row)\n"
        "        V.append(row); back.append(bptr)\n"
        "    fin, last = NEG, None\n"
        "    for t in sorted(V[n - 1]):\n"
        "        cand = V[n - 1][t] + F[t]\n"
        "        if cand > fin: fin, last = cand, t\n"
        "    out = [None] * n\n"
        "    for i in range(n - 1, -1, -1):\n"
        "        out[i] = last\n"
        "        last = back[i][last]\n"
        "    if mode == \"viterbi\":\n"
        "        emit(out)\n"
        "    else:\n"
        "        fw = []\n"
        "        for i, w in enumerate(words):\n"
        "            row = {}\n"
        "            for t in cands(w):\n";
    static const char p2[] =
        "                e = emiss(w, t)\n"
        "                row[t] = e + S[t] if i == 0 else e + lse([fw[i - 1][a] + T[a][t] for a in sorted(fw[i - 1])])\n"
        "            fw.append(prune(row))\n"
        "        Z = lse([fw[n - 1][t] + F[t] for t in sorted(fw[n - 1])])\n"
        "        bw = [{} for _ in range(n)]\n"
        "        for t in tags: bw[n - 1][t] = F[t]\n"
        "        for i in range(n - 2, -1, -1):\n"
        "            for a in tags:\n"
        "                bw[i][a] = lse([T[a][b] + emiss(words[i + 1], b) + bw[i + 1].get(b, NEG) for b in cands(words[i + 1])])\n"
        "        marg = [{t: (math.exp(fw[i][t] + bw[i][t] - Z) if math.isfinite(Z) else 0.0)\n"
        "                 for t in sorted(fw[i])} for i in range(n)]\n"
        "        emit({\"tags\": out, \"log_likelihood\": (Z if math.isfinite(Z) else None), \"marginals\": marg})\n"
        "try:\n"
        "    run()\n"
        "except SystemExit:\n"
        "    raise\n"
        "except BaseException as e:\n"
        "    die(\"invalid request: \" + type(e).__name__)\n";
    char program[16384];
    const char *const parts[] = {p0,p1,p2};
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
