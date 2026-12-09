#ifndef MULIB_PCFG_H
#define MULIB_PCFG_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: probabilistic CKY Viterbi/inside parsing over a request-supplied PCFG.
 * 2. Request: {"grammar":str (restricted NLTK PCFG text: "A -> B C [p]", quoted
 *    terminals, optional "start S" line; or object {"start":str,"rules":
 *    [[lhs,[rhs...],p],...]} with "@word" meaning a terminal), "tokens":[str]
 *    (non-empty, <=max_tokens), optional "params":{"mode":"viterbi"|"inside"
 *    (default viterbi), "beam":int 0..256 categories/cell (0=off), "max_tokens":int
 *    1..128 (64), "max_rules":int 1..20000 (4096), "max_unary":int 0..64 (8)}.
 *    Probabilities must be finite in [0,1]; rules have 1 or 2 RHS symbols; text <=200000 chars.
 * 3. Response: viterbi -> [bracketed tree strings] ([] if no parse), NLTK-style
 *    "(S (NP dog) (VP barks))"; inside -> {"trees":[...],"log_viterbi":float|null,
 *    "log_inside":float|null,"start":str}.
 * 4. Errors: malformed/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False); internal exceptions use the
 *    same error object with a stable class name.
 * 5. Dependencies: Python stdlib (json, sys, math, re); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: chart[(i,j)] maps a nonterminal to the best log-probability (Viterbi)
 *    or log-sum inside weight for the half-open span [i,j); widths ascend, splits k
 *    ascend, rules are sorted by lhs/rhs; first strictly better derivation wins ties.
 *    Unary rules are applied by at most max_unary relaxation rounds; beam prunes by
 *    (-logp,symbol). Log-domain arithmetic: log p added, stable logsumexp for inside;
 *    -inf is unreachable and is emitted as null. O(n^3*|R| + n^2*max_unary*|U|*|N|)
 *    time, O(n^2*|N|) space; n<=max_tokens, |R|<=max_rules.
 * 7. Simplifications: unary/binary and lexical rules only (no epsilon, no >2 arity,
 *    no automatic binarisation), no renormalisation of supplied probabilities, no
 *    k-best or n-best lists, no unknown-word smoothing, no grammar induction.
 *    Unlike nltk.parse.ViterbiParser, no trained/treebank grammar or model file is
 *    used; the bracketed string is a compatible textual shape, not NLTK Tree objects.
 */
static inline int mulib_pcfg_run(int input, int output)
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
        "    if mode not in (\"viterbi\", \"inside\"): die(\"params.mode unsupported\")\n"
        "    mt = integ(p.get(\"max_tokens\", 64), \"params.max_tokens\", 1, 128)\n"
        "    mr = integ(p.get(\"max_rules\", 4096), \"params.max_rules\", 1, 20000)\n"
        "    mu = integ(p.get(\"max_unary\", 8), \"params.max_unary\", 0, 64)\n"
        "    beam = integ(p.get(\"beam\", 0), \"params.beam\", 0, 256)\n"
        "    tokens = strs(r[\"tokens\"] if \"tokens\" in r else die(\"missing tokens\"), \"tokens\", mt, 256)\n"
        "    if not tokens: die(\"tokens must be non-empty\")\n"
        "    g = r[\"grammar\"] if \"grammar\" in r else die(\"missing grammar\")\n"
        "    import re\n"
        "    rules, start = [], None\n"
        "    if isinstance(g, str):\n"
        "        text(g, \"grammar\", 200000)\n"
        "        for line in g.splitlines():\n"
        "            s = line.strip()\n"
        "            if not s or s.startswith(\"%\") or s.startswith(\"#\"): continue\n"
        "            if s.lower().startswith(\"start\"):\n"
        "                start = s.split()[1] if len(s.split()) > 1 else \"S\"\n"
        "                continue\n"
        "            m = re.match(r\"^(\\S+)\\s*->\\s*(.*?)\\s*(?:\\[\\s*([^\\]]*)\\s*\\])?$\", s)\n"
        "            if not m: die(\"bad grammar line\")\n"
        "            lhs, rhs, pr = m.group(1), m.group(2).strip(), m.group(3)\n"
        "            if pr is None: die(\"missing rule probability\")\n"
        "            syms = []\n"
        "            for a, b, c in re.findall(r\"'([^']*)'|\\\"([^\\\"]*)\\\"|(\\S+)\", rhs):\n";
    static const char p1[] =
        "                syms.append(\"@\" + (a if a else b) if (a or b) else c)\n"
        "            rules.append([lhs, syms, float(pr)])\n"
        "        if start is None: start = \"S\"\n"
        "    elif isinstance(g, dict):\n"
        "        start = text(g.get(\"start\", \"S\"), \"grammar.start\", 256)\n"
        "        rules = seq(g.get(\"rules\", []), \"grammar.rules\", mr)\n"
        "    else: die(\"grammar must be string or object\")\n"
        "    if len(rules) > mr: die(\"grammar.rules too long\")\n"
        "    start = text(start, \"start\", 256)\n"
        "    if len(set(tokens)) > mt: die(\"tokens too long\")\n"
        "    lex, un, binr = {}, {}, {}\n"
        "    for rr in rules:\n"
        "        rr = seq(rr, \"rule\", 32)\n"
        "        if len(rr) != 3: die(\"rule must be [lhs,rhs,prob]\")\n"
        "        lhs, rhs, pr = text(rr[0], \"lhs\", 256), strs(rr[1], \"rhs\", 8, 256), num(rr[2], \"prob\", 0.0, 1.0)\n"
        "        if not lhs or lhs.startswith(\"@\") or len(rhs) not in (1, 2): die(\"bad rule shape\")\n"
        "        if pr <= 0.0: continue\n"
        "        lp = math.log(pr)\n"
        "        if len(rhs) == 1 and rhs[0].startswith(\"@\"): lex.setdefault(rhs[0][1:], []).append((lhs, lp))\n"
        "        elif len(rhs) == 1: un.setdefault(rhs[0], []).append((lhs, lp))\n"
        "        elif rhs[0].startswith(\"@\") or rhs[1].startswith(\"@\"): die(\"terminal in binary rule\")\n"
        "        else: binr.setdefault((rhs[0], rhs[1]), []).append((lhs, lp))\n"
        "    for d in (lex, un, binr):\n"
        "        for k in d: d[k] = sorted(d[k])\n"
        "    pairs = sorted(binr)\n"
        "    NEG = float(\"-inf\")\n"
        "    def prune(cell, is_forward):\n"
        "        if not beam or len(cell) <= beam: return cell\n"
        "        key = (lambda kv: (-kv[1], kv[0])) if is_forward else (lambda kv: (-kv[1][0], kv[0]))\n"
        "        return dict(sorted(cell.items(), key=key)[:beam])\n"
        "    def closure(cell, i, j, bp):\n"
        "        for _ in range(mu):\n"
        "            changed = False\n"
        "            for child, val in sorted(cell.items()):\n"
        "                cv = val[0]\n"
        "                if cv == NEG: continue\n"
        "                for par, lp in un.get(child, []):\n"
        "                    cand = cv + lp\n"
        "                    if cand > cell.get(par, (NEG, None))[0]:\n"
        "                        cell[par] = (cand, (\"unary\", child))\n"
        "                        bp[(i, j, par)] = (\"unary\", child)\n"
        "                        changed = True\n"
        "            if not changed: break\n"
        "    def fclosure(cell):\n"
        "        delta = dict(cell)\n"
        "        for _ in range(mu):\n"
        "            nd = {}\n"
        "            for child, cv in delta.items():\n"
        "                for par, lp in un.get(child, []):\n"
        "                    cand = cv + lp\n"
        "                    cur = nd.get(par, NEG)\n"
        "                    nd[par] = lse([cur, cand]) if cur != NEG else cand\n"
        "            if not nd: break\n"
        "            for par, v in nd.items():\n"
        "                cur = cell.get(par, NEG)\n"
        "                cell[par] = lse([cur, v]) if cur != NEG else v\n"
        "            delta = nd\n";
    static const char p2[] =
        "    # Viterbi (log-domain max-product) chart\n"
        "    vchart, bp = {}, {}\n"
        "    for i, t in enumerate(tokens):\n"
        "        cell = {}\n"
        "        for lhs, lp in lex.get(t, []):\n"
        "            if lp > cell.get(lhs, (NEG,))[0]: cell[lhs] = (lp, (\"lex\", t))\n"
        "        closure(cell, i, i + 1, bp)\n"
        "        for sym, (sc, b) in cell.items(): bp[(i, i + 1, sym)] = b\n"
        "        vchart[(i, i + 1)] = prune(cell, False)\n"
        "    for w in range(2, len(tokens) + 1):\n"
        "        for i in range(0, len(tokens) - w + 1):\n"
        "            j, cell = i + w, {}\n"
        "            for k in range(i + 1, j):\n"
        "                lc, rc = vchart[(i, k)], vchart[(k, j)]\n"
        "                for a, b in pairs:\n"
        "                    if a not in lc or b not in rc: continue\n"
        "                    base = lc[a][0] + rc[b][0]\n"
        "                    for par, lp in binr[(a, b)]:\n"
        "                        cand = base + lp\n"
        "                        if cand > cell.get(par, (NEG,))[0]: cell[par] = (cand, (\"bin\", k, a, b))\n"
        "            closure(cell, i, j, bp)\n"
        "            vchart[(i, j)] = prune(cell, False)\n"
        "            for sym, (sc, b) in cell.items(): bp[(i, j, sym)] = b\n"
        "    n = len(tokens)\n"
        "    best = vchart.get((0, n), {}).get(start, (NEG, None))[0]\n"
        "    def build(i, j, sym):\n"
        "        b = bp[(i, j, sym)]\n"
        "        if b[0] == \"lex\": return \"(\" + sym + \" \" + b[1] + \")\"\n"
        "        if b[0] == \"unary\": return \"(\" + sym + \" \" + build(i, j, b[1]) + \")\"\n"
        "        k, a, c = b[1], b[2], b[3]\n"
        "        return \"(\" + sym + \" \" + build(i, k, a) + \" \" + build(k, j, c) + \")\"\n"
        "    trees = [build(0, n, start)] if best != NEG else []\n"
        "    if mode == \"viterbi\":\n"
        "        emit(trees)\n"
        "    else:\n"
        "        fchart = {}\n"
        "        for i, t in enumerate(tokens):\n"
        "            cell = {}\n"
        "            for lhs, lp in lex.get(t, []): cell[lhs] = lse([cell.get(lhs, NEG), lp])\n"
        "            fclosure(cell)\n"
        "            fchart[(i, i + 1)] = prune(cell, True)\n"
        "        for w in range(2, n + 1):\n"
        "            for i in range(0, n - w + 1):\n"
        "                j, cell = i + w, {}\n"
        "                for k in range(i + 1, j):\n"
        "                    lc, rc = fchart[(i, k)], fchart[(k, j)]\n"
        "                    for a, b in pairs:\n"
        "                        if a not in lc or b not in rc: continue\n"
        "                        base = lc[a] + rc[b]\n"
        "                        for par, lp in binr[(a, b)]:\n"
        "                            cand = base + lp\n"
        "                            cur = cell.get(par, NEG)\n"
        "                            cell[par] = lse([cur, cand]) if cur != NEG else cand\n"
        "                fclosure(cell)\n"
        "                fchart[(i, j)] = prune(cell, True)\n"
        "        ins = fchart.get((0, n), {}).get(start, NEG)\n"
        "        emit({\"trees\": trees, \"log_viterbi\": (best if best != NEG else None),\n"
        "              \"log_inside\": (ins if ins != NEG else None), \"start\": start})\n"
        "try:\n"
        "    run()\n";
    static const char p3[] =
        "except SystemExit:\n"
        "    raise\n"
        "except BaseException as e:\n"
        "    die(\"invalid request: \" + type(e).__name__)\n";
    char program[16384];
    const char *const parts[] = {p0,p1,p2,p3};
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
