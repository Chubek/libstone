#ifndef MULIB_CKY_H
#define MULIB_CKY_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: Boolean CKY recognition (and backpointer reconstruction) for a request-supplied CNF grammar.
 * 2. Request: {"tokens":[str] (non-empty, <=max_tokens), "lexical":{str:[str]},
 *    "binary":[[parent,left,right],...], "start":str, optional "params":{
 *    "mode":"recognize"|"tree"|"chart" (default recognize), "unary":[[parent,child],...]
 *    (default []), "max_tokens":int 1..128 (64), "max_rules":int 1..20000 (4096),
 *    "max_unary":int 0..64 unary-closure rounds (8)}. Caps: <=4096 lexical keys,
 *    <=256 categories/key, <=1024 unary rules, <=256 chars per string.
 * 3. Response: recognize -> bool; chart -> {"accepted":bool,"cells":[{"span":[i,j],
 *    "categories":[sorted str]}]} ordered by (i,j); tree -> nested [symbol,child...]
 *    with [symbol,token] leaves, or null when start is not in the goal cell.
 * 4. Errors: malformed/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False). Unexpected internal exceptions
 *    are reported through the same error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend mulib_nlp_process.
 * 6. Algorithm: chart[(i,j)] is the set of categories spanning half-open token interval
 *    [i,j); widths 2..n fill cells from split k in (i,j) using indexed (left,right)->parents
 *    rules, then a bounded unary closure. O(n^3 * |binary| + n^2 * max_unary * |unary| * |N|)
 *    time, O(n^2 * |N|) space, n<=max_tokens, |binary|<=max_rules. Scores are Boolean:
 *    no log-domain arithmetic is needed (probabilities are handled by mulib-pcfg.h).
 *    Ties are broken by smallest split k, then lexicographic (left,right), then sorted
 *    parents; the first backpointer stored wins.
 * 7. Simplifications: CNF binary rules plus optional unary chains only; no epsilon
 *    productions, no grammar probabilities, no parse ranking, no k-best or beam search.
 *    Unlike a trained nltk/spaCy parser, the grammar and lexicon are entirely supplied
 *    in the request; no hidden training data or model files are used.
 */
static inline int mulib_cky_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"recognize\"), \"params.mode\", 32)\n"
        "    if mode not in (\"recognize\", \"tree\", \"chart\"): die(\"params.mode unsupported\")\n"
        "    mt = integ(p.get(\"max_tokens\", 64), \"params.max_tokens\", 1, 128)\n"
        "    mr = integ(p.get(\"max_rules\", 4096), \"params.max_rules\", 1, 20000)\n"
        "    mu = integ(p.get(\"max_unary\", 8), \"params.max_unary\", 0, 64)\n"
        "    tokens = strs(r[\"tokens\"] if \"tokens\" in r else die(\"missing tokens\"), \"tokens\", mt, 256)\n"
        "    if not tokens: die(\"tokens must be non-empty\")\n"
        "    lex = obj(r[\"lexical\"] if \"lexical\" in r else die(\"missing lexical\"), \"lexical\")\n"
        "    if len(lex) > 4096: die(\"lexical too large\")\n"
        "    lexical = {}\n"
        "    for key in sorted(lex):\n"
        "        text(key, \"lexical key\", 256)\n"
        "        lexical[key] = sorted(set(strs(lex[key], \"lexical[\" + key + \"]\", 256)))\n"
        "        if len(lexical[key]) > 256: die(\"lexical categories too many\")\n"
        "    binary = seq(r[\"binary\"] if \"binary\" in r else die(\"missing binary\"), \"binary\", mr)\n"
        "    rules = set()\n"
        "    for t in binary:\n"
        "        t = strs(t, \"binary rule\", 3, 256)\n"
        "        if len(t) != 3: die(\"binary rule must be [parent,left,right]\")\n"
        "        rules.add(tuple(t))\n"
        "    rules = sorted(rules)\n"
        "    unary = seq(p.get(\"unary\", []), \"params.unary\", 1024)\n"
        "    urules = set()\n"
        "    for t in unary:\n"
        "        t = strs(t, \"unary rule\", 2, 256)\n"
        "        if len(t) != 2: die(\"unary rule must be [parent,child]\")\n";
    static const char p1[] =
        "        urules.add(tuple(t))\n"
        "    urules = sorted(urules)\n"
        "    start = text(r[\"start\"] if \"start\" in r else die(\"missing start\"), \"start\", 256)\n"
        "    by_pair = {}\n"
        "    for par, a, b in rules: by_pair.setdefault((a, b), []).append(par)\n"
        "    pairs = sorted(by_pair)\n"
        "    n = len(tokens)\n"
        "    chart, back = {}, {}\n"
        "    def closure(i, j):\n"
        "        for _ in range(mu):\n"
        "            cur = sorted(chart[(i, j)]) if (i, j) in chart else []\n"
        "            added = []\n"
        "            for c in cur:\n"
        "                for par, ch in urules:\n"
        "                    if ch == c and par not in chart.get((i, j), ()): added.append((par, c))\n"
        "            if not added: break\n"
        "            for par, ch in added:\n"
        "                if par not in chart.setdefault((i, j), set()):\n"
        "                    chart[(i, j)].add(par)\n"
        "                    back[(i, j, par)] = (\"unary\", ch)\n"
        "    for i, t in enumerate(tokens):\n"
        "        cell = set(lexical.get(t, []))\n"
        "        chart[(i, i + 1)] = cell\n"
        "        for c in sorted(cell): back[(i, i + 1, c)] = (\"lex\",)\n"
        "        closure(i, i + 1)\n"
        "    for width in range(2, n + 1):\n"
        "        for i in range(0, n - width + 1):\n"
        "            j = i + width\n"
        "            cell = set()\n"
        "            for k in range(i + 1, j):\n"
        "                lc, rc = chart.get((i, k), ()), chart.get((k, j), ())\n"
        "                for a, b in pairs:\n"
        "                    if a in lc and b in rc:\n"
        "                        for par in by_pair[(a, b)]:\n"
        "                            if par not in cell:\n"
        "                                cell.add(par)\n"
        "                                back[(i, j, par)] = (\"bin\", k, a, b)\n"
        "            chart[(i, j)] = cell\n"
        "            closure(i, j)\n"
        "    accepted = start in chart.get((0, n), ())\n"
        "    if mode == \"recognize\":\n"
        "        emit(bool(accepted))\n"
        "    elif mode == \"chart\":\n"
        "        cells = [{\"span\": [i, j], \"categories\": sorted(chart[(i, j)])}\n"
        "                 for i in range(n) for j in range(i + 1, n + 1)]\n"
        "        emit({\"accepted\": bool(accepted), \"cells\": cells})\n"
        "    else:\n"
        "        def build(i, j, sym):\n"
        "            bp = back[(i, j, sym)]\n"
        "            if bp[0] == \"lex\": return [sym, tokens[i]]\n"
        "            if bp[0] == \"unary\": return [sym, build(i, j, bp[1])]\n"
        "            k, a, b = bp[1], bp[2], bp[3]\n"
        "            return [sym, build(i, k, a), build(k, j, b)]\n"
        "        emit(build(0, n, start) if accepted else None)\n"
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
