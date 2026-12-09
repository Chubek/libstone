#ifndef MULIB_CRF_H
#define MULIB_CRF_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: first-order linear-chain CRF decoding over request-supplied feature weights.
 * 2. Request: {"model":object (or JSON string holding that object), "features":[dict]}
 *    (non-empty, <=max_tokens). model: {"labels":[str] (unique, <=max_labels),
 *    "state_weights":{feature:{label:float}}, "transitions":{prev:{cur:float}},
 *    "start_weights":{label:float}, "end_weights":{label:float},
 *    "default_state":float(0), "default_transition":float(0)}. feature key fires
 *    as "bias" for every token, "attr=value" for string values, "attr" with numeric
 *    coefficient for numeric values. Optional "params":{"mode":"viterbi"|"forward"
 *    (default viterbi), "max_tokens":int 1..1024 (512), "max_labels":int 1..128 (64)}.
 *    Caps: <=4096 state keys, <=64 attributes/token, weights finite in [-1e6,1e6].
 * 3. Response: viterbi -> [label str] (baseline); forward ->
 *    {"labels":[str],"log_partition":float|null,"marginals":[{label:float}]}.
 * 4. Errors: bad/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False); internal exceptions use
 *    the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: additive log-domain potentials (weights are log scores, no
 *    exponentiation in Viterbi): V[t][y]=emission(t,y)+max_a(V[t-1][a]+T[a][y]+start),
 *    with backpointers; forward mode adds a forward/backward dynamic program with
 *    stable logsumexp for Z and posterior marginals. O(n*|Y|^2 + n*|Y|*|Ftok|) time,
 *    O(n*|Y|) space; n<=max_tokens, |Y|<=max_labels. Ties: labels sorted, splits and
 *    rules in fixed order, first strictly better path wins. No RNG.
 * 7. Simplifications: first-order transitions and supplied linear weights only; no
 *    CRFsuite model file reading (model is inline JSON, not a path), no training,
 *    no higher-order/crf-feature templates beyond attr=value, no transition-feature
 *    functions, no k-best decoding. This is not pycrfsuite's feature format or its
 *    trained models; no hidden training data.
 */
static inline int mulib_crf_run(int input, int output)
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
        "    ml = integ(p.get(\"max_labels\", 64), \"params.max_labels\", 1, 128)\n"
        "    m = r[\"model\"] if \"model\" in r else die(\"missing model\")\n"
        "    if isinstance(m, str):\n"
        "        try: m = json.loads(m)\n"
        "        except Exception: die(\"model string must be inline JSON weights\")\n"
        "    m = obj(m, \"model\")\n"
        "    labels = sorted(set(strs(m[\"labels\"] if \"labels\" in m else die(\"missing model.labels\"), \"model.labels\", ml)))\n"
        "    if not labels or len(labels) > ml: die(\"model.labels invalid\")\n"
        "    features = seq(r[\"features\"] if \"features\" in r else die(\"missing features\"), \"features\", mt)\n"
        "    if not features: die(\"features must be non-empty\")\n"
        "    sw = obj(m.get(\"state_weights\", {}), \"model.state_weights\")\n"
        "    if len(sw) > 4096: die(\"model.state_weights too large\")\n"
        "    dstate = num(m.get(\"default_state\", 0.0), \"model.default_state\", -1e6, 1e6)\n"
        "    dtrans = num(m.get(\"default_transition\", 0.0), \"model.default_transition\", -1e6, 1e6)\n"
        "    state = {}\n"
        "    for k in sorted(sw):\n"
        "        text(k, \"state key\", 256)\n"
        "        row = obj(sw[k], \"state_weights row\")\n"
        "        if len(row) > ml: die(\"state row too large\")\n"
        "        for y in row:\n"
        "            if y not in labels: die(\"unknown state label\")\n";
    static const char p1[] =
        "        state[k] = {y: num(row.get(y, dstate), \"state weight\", -1e6, 1e6) for y in labels}\n"
        "    trans = obj(m.get(\"transitions\", {}), \"model.transitions\")\n"
        "    if len(trans) > ml: die(\"model.transitions too large\")\n"
        "    T = {a: {b: dtrans for b in labels} for a in labels}\n"
        "    for a in sorted(trans):\n"
        "        if a not in T: die(\"unknown transition label\")\n"
        "        row = obj(trans[a], \"transition row\")\n"
        "        if len(row) > ml: die(\"transition row too large\")\n"
        "        for b in sorted(row):\n"
        "            if b not in T: die(\"unknown transition label\")\n"
        "            T[a][b] = num(row[b], \"transition\", -1e6, 1e6)\n"
        "    st = obj(m.get(\"start_weights\", {}), \"model.start_weights\")\n"
        "    en = obj(m.get(\"end_weights\", {}), \"model.end_weights\")\n"
        "    for d in (st, en):\n"
        "        for y in d:\n"
        "            if y not in labels: die(\"unknown boundary label\")\n"
        "    S = {y: num(st.get(y, 0.0), \"start weight\", -1e6, 1e6) for y in labels}\n"
        "    E = {y: num(en.get(y, 0.0), \"end weight\", -1e6, 1e6) for y in labels}\n"
        "    tokkeys = []\n"
        "    for t, tok in enumerate(features):\n"
        "        obj(tok, \"features[\" + str(t) + \"]\")\n"
        "        if len(tok) > 64: die(\"features token too large\")\n"
        "        ks = [(\"bias\", 1.0)]\n"
        "        for a in sorted(tok):\n"
        "            v = tok[a]\n"
        "            if isinstance(v, str): ks.append((a + \"=\" + v, 1.0))\n"
        "            else: ks.append((a, num(v, \"feature value\", -1e6, 1e6)))\n"
        "        tokkeys.append(ks)\n"
        "    def emission(t, y):\n"
        "        return sum(state.get(k, {}).get(y, dstate) * v for k, v in tokkeys[t])\n"
        "    def tran(a, b):\n"
        "        return T[a][b]\n"
        "    NEG = float(\"-inf\")\n"
        "    n, V, back = len(features), [], []\n"
        "    for t in range(n):\n"
        "        row, bptr = {}, {}\n"
        "        for y in labels:\n"
        "            e = emission(t, y)\n"
        "            if t == 0:\n"
        "                row[y], bptr[y] = e + S[y], None\n"
        "            else:\n"
        "                best, arg = NEG, None\n"
        "                for a in labels:\n"
        "                    if V[t - 1][a] == NEG: continue\n"
        "                    cand = V[t - 1][a] + tran(a, y)\n"
        "                    if cand > best: best, arg = cand, a\n"
        "                row[y], bptr[y] = best + e, arg\n"
        "        V.append(row); back.append(bptr)\n"
        "    fin, last = NEG, None\n"
        "    for y in labels:\n"
        "        cand = V[n - 1][y] + E[y]\n"
        "        if cand > fin: fin, last = cand, y\n"
        "    tags = [None] * n\n"
        "    for t in range(n - 1, -1, -1):\n"
        "        tags[t] = last\n"
        "        last = back[t][last]\n"
        "    if mode == \"viterbi\":\n"
        "        emit(tags)\n"
        "    else:\n"
        "        F = []\n"
        "        for t in range(n):\n"
        "            row = {}\n"
        "            for y in labels:\n"
        "                e = emission(t, y)\n"
        "                if t == 0: row[y] = e + S[y]\n"
        "                else: row[y] = e + lse([F[t - 1][a] + tran(a, y) for a in labels])\n"
        "            F.append(row)\n";
    static const char p2[] =
        "        Z = lse([F[n - 1][y] + E[y] for y in labels])\n"
        "        B = [{} for _ in range(n)]\n"
        "        for y in labels: B[n - 1][y] = E[y]\n"
        "        for t in range(n - 2, -1, -1):\n"
        "            for a in labels:\n"
        "                B[t][a] = lse([tran(a, b) + emission(t + 1, b) + B[t + 1][b] for b in labels])\n"
        "        marg = []\n"
        "        for t in range(n):\n"
        "            marg.append({y: (math.exp(F[t][y] + B[t][y] - Z) if math.isfinite(Z) else 0.0)\n"
        "                         for y in labels})\n"
        "        emit({\"labels\": tags, \"log_partition\": (Z if math.isfinite(Z) else None), \"marginals\": marg})\n"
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
