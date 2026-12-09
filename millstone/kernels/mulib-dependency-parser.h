#ifndef MULIB_DEPENDENCY_PARSER_H
#define MULIB_DEPENDENCY_PARSER_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: projective first-order dependency parsing by Eisner's chart dynamic
 *    program over request-supplied arc weights and labels.
 * 2. Request: {"model":object (or JSON string of that object), "text":str}
 *    (non-empty whitespace-separated tokens, <=max_tokens). model: {"labels":[str]
 *    (default ["dep"]), "arc_weights": either {"h:d":float|{label:float}} or
 *    [[h,d,label,weight],...], "label_bias":{label:float}, "default_weight":float
 *    (-1.0)}. Index 0 is the artificial ROOT; token dependents are 1..n.
 *    Optional "params":{"mode":"parse"|"score" (default parse), "max_tokens":int
 *    1..64 (64), "max_labels":int 1..32 (16), "max_arcs":int 1..8192 (4096)}.
 * 3. Response: parse -> [[head_index,label],...] for each token (0-based token index,
 *    root's head is its own index, spaCy head.i/dep_ compatible shape); score ->
 *    {"heads":[...],"score":float,"projective":true,"tokens":[str]}.
 * 4. Errors: bad/oversized request or impossible parse -> exactly {"error":"..."}
 *    on stdout, exit 2; success exit 0 with strict JSON (allow_nan=False);
 *    internal exceptions use the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: complete/incomplete charts C[i][j][dir], I[i][j][dir] for closed
 *    spans 0<=i<=j<=n and dir 0/1 (head at left/right endpoint); widths ascend,
 *    split k ascends; I adds exactly one arc score, C combines C+I; final cell is
 *    C[0][n][0] (ROOT-headed). Scores are additive log-domain potentials; -inf is
 *    unreachable; ties keep the smallest split and first strictly better arc, labels
 *    are sorted. O(n^3 + n^2*|labels|) time and O(n^2) space; n<=max_tokens,
 *    <=max_arcs weight entries, <=max_labels labels. No RNG.
 * 7. Simplifications: projective trees only (no non-projective arcs), no
 *    second-order/sibling/grandparent features, no neural or transition-based
 *    parser, no learned model file. text is whitespace-tokenised rather than
 *    spaCy-tokenised; labels are chosen from supplied weights, not a trained
 *    label classifier; no hidden training data.
 */
static inline int mulib_dependency_parser_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"parse\"), \"params.mode\", 32)\n"
        "    if mode not in (\"parse\", \"score\"): die(\"params.mode unsupported\")\n"
        "    mt = integ(p.get(\"max_tokens\", 64), \"params.max_tokens\", 1, 64)\n"
        "    ml = integ(p.get(\"max_labels\", 16), \"params.max_labels\", 1, 32)\n"
        "    ma = integ(p.get(\"max_arcs\", 4096), \"params.max_arcs\", 1, 8192)\n"
        "    s = text(r[\"text\"] if \"text\" in r else die(\"missing text\"), \"text\", 200000)\n"
        "    words = s.split()\n"
        "    if not words: die(\"text must contain tokens\")\n"
        "    if len(words) > mt: die(\"text too many tokens\")\n"
        "    for w in words: text(w, \"token\", 256)\n"
        "    n = len(words)\n"
        "    N = n + 1\n"
        "    m = r[\"model\"] if \"model\" in r else die(\"missing model\")\n"
        "    if isinstance(m, str):\n"
        "        try: m = json.loads(m)\n"
        "        except Exception: die(\"model string must be inline JSON weights\")\n"
        "    m = obj(m, \"model\")\n"
        "    labels = sorted(set(strs(m.get(\"labels\", [\"dep\"]), \"model.labels\", ml)))\n"
        "    if not labels or len(labels) > ml: die(\"model.labels invalid\")\n"
        "    bias = obj(m.get(\"label_bias\", {}), \"model.label_bias\")\n"
        "    B0 = {}\n"
        "    for t in sorted(bias):\n"
        "        if t not in labels: die(\"unknown bias label\")\n"
        "        B0[t] = num(bias[t], \"label bias\", -1e6, 1e6)\n"
        "    dw = num(m.get(\"default_weight\", -1.0), \"model.default_weight\", -1e6, 1e6)\n"
        "    aw = m.get(\"arc_weights\", {})\n"
        "    explicit = {}\n"
        "    if isinstance(aw, list):\n";
    static const char p1[] =
        "        aw = seq(aw, \"model.arc_weights\", ma)\n"
        "        for e in aw:\n"
        "            e = seq(e, \"arc weight entry\", 4)\n"
        "            if len(e) != 4: die(\"arc weight entry must be [h,d,label,w]\")\n"
        "            h, d, lab = integ(e[0], \"h\", 0, mt), integ(e[1], \"d\", 0, mt), text(e[2], \"label\", 256)\n"
        "            if h > n or d < 1 or d > n: die(\"arc index out of range\")\n"
        "            if lab not in labels: die(\"unknown arc label\")\n"
        "            explicit.setdefault((h, d), {})[lab] = num(e[3], \"arc weight\", -1e6, 1e6)\n"
        "    elif isinstance(aw, dict):\n"
        "        if len(aw) > ma: die(\"model.arc_weights too large\")\n"
        "        for k in sorted(aw):\n"
        "            kk = k.split(\":\")\n"
        "            if len(kk) != 2: die(\"arc key must be h:d\")\n"
        "            try: h, d = int(kk[0]), int(kk[1])\n"
        "            except Exception: die(\"arc key must be h:d\")\n"
        "            if h < 0 or h > n or d < 1 or d > n: die(\"arc index out of range\")\n"
        "            val = aw[k]\n"
        "            if isinstance(val, (int, float)) and not isinstance(val, bool):\n"
        "                explicit[(h, d)] = {t: num(val, \"arc weight\", -1e6, 1e6) for t in labels}\n"
        "            else:\n"
        "                row = obj(val, \"arc row\")\n"
        "                for t in sorted(row):\n"
        "                    if t not in labels: die(\"unknown arc label\")\n"
        "                    explicit.setdefault((h, d), {})[t] = num(row[t], \"arc weight\", -1e6, 1e6)\n"
        "    else: die(\"model.arc_weights must be list or object\")\n"
        "    if len(explicit) > ma: die(\"model.arc_weights too large\")\n"
        "    NEG = float(\"-inf\")\n"
        "    def score(h, d):\n"
        "        if h < 0 or h > n or d < 1 or d > n or (h > 0 and h == d): return NEG, None\n"
        "        best, arg = NEG, None\n"
        "        row = explicit.get((h, d), {})\n"
        "        for t in labels:\n"
        "            cand = row.get(t, dw) + B0.get(t, 0.0)\n"
        "            if cand > best: best, arg = cand, t\n"
        "        return best, arg\n"
        "    arc = {(h, d): score(h, d) for h in range(N) for d in range(N)}\n"
        "    C = [[[NEG, NEG] for _ in range(N)] for _ in range(N)]\n"
        "    I = [[[NEG, NEG] for _ in range(N)] for _ in range(N)]\n"
        "    Bp = {}\n"
        "    for i in range(1, N): C[i][i][0] = C[i][i][1] = 0.0\n"
        "    for w in range(1, n):\n"
        "        for i in range(1, n - w + 1):\n"
        "            j = i + w\n"
        "            for k in range(i, j):\n"
        "                base = C[i][k][0] + C[k + 1][j][1]\n"
        "                if base == NEG: continue\n"
        "                cand = base + arc[(i, j)][0]\n"
        "                if cand > I[i][j][0]: I[i][j][0], Bp[(\"I\", i, j, 0)] = cand, k\n"
        "                cand = base + arc[(j, i)][0]\n"
        "                if cand > I[i][j][1]: I[i][j][1], Bp[(\"I\", i, j, 1)] = cand, k\n"
        "            for k in range(i, j):\n"
        "                cand = C[i][k][0] + I[k][j][0]\n"
        "                if cand > C[i][j][0]: C[i][j][0], Bp[(\"C\", i, j, 0)] = cand, k\n"
        "            for k in range(i + 1, j + 1):\n";
    static const char p2[] =
        "                cand = I[i][k][1] + C[k][j][1]\n"
        "                if cand > C[i][j][1]: C[i][j][1], Bp[(\"C\", i, j, 1)] = cand, k\n"
        "    def walk(kind, i, j, d):\n"
        "        if kind == \"C\" and i == j: return []\n"
        "        k = Bp[(kind, i, j, d)]\n"
        "        if kind == \"C\":\n"
        "            if d == 0: return walk(\"C\", i, k, 0) + walk(\"I\", k, j, 0)\n"
        "            return walk(\"I\", i, k, 1) + walk(\"C\", k, j, 1)\n"
        "        out = walk(\"C\", i, k, 0) + walk(\"C\", k + 1, j, 1)\n"
        "        return out + ([(i, j)] if d == 0 else [(j, i)])\n"
        "    best, root = NEG, None\n"
        "    for h in range(1, n + 1):\n"
        "        cand = C[1][h][1] + C[h][n][0] + arc[(0, h)][0]\n"
        "        if cand > best: best, root = cand, h\n"
        "    if best == NEG: die(\"no projective parse\")\n"
        "    arcs = walk(\"C\", 1, root, 1) + walk(\"C\", root, n, 0) + [(0, root)]\n"
        "    heads = []\n"
        "    for d in range(1, n + 1):\n"
        "        h = next(a for a, b in arcs if b == d)\n"
        "        heads.append([h - 1 if h > 0 else d - 1, arc[(h, d)][1]])\n"
        "    if mode == \"parse\":\n"
        "        emit(heads)\n"
        "    else:\n"
        "        emit({\"heads\": heads, \"score\": best, \"projective\": True, \"tokens\": words})\n"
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
