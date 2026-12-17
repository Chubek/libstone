#ifndef MULIB_PHONEME_H
#define MULIB_PHONEME_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: map phones to inventory indices and optionally align phone sequences
 *    by a weighted Levenshtein dynamic program.
 * 2. Request: {"phones":[str] (non-empty, <=max_phones), "inventory":[str]
 *    (non-empty, unique, <=max_inventory)}, optional "params":{"mode":
 *    "indices"|"counts"|"distance" (default indices), "oov":"error"|"skip"|"index"
 *    (default error), "oov_index":int>=0 (default len(inventory)),
 *    "reference":[str] (for distance), "costs":{"insert","delete","substitute"}=
 *    floats>=0 (1.0), "max_phones":int 1..4096 (4096), "max_inventory":int 1..512
 *    (512), "max_reference":int 1..4096 (4096), "max_cells":int 1..1000000
 *    (250000)}. Symbols <=64 chars; costs finite <=1e6.
 * 3. Response: indices -> [int] (baseline inventory.index shape); counts ->
 *    {"indices":[int],"counts":{index_str:int},"length":int}; distance ->
 *    {"indices":[int],"distance":float,"operations":[[op,phone,ref]]} with ops
 *    match/substitute/delete/insert in left-to-right order.
 * 4. Errors: bad/oversized request, OOV phone in error mode or DP over cap ->
 *    exactly {"error":"..."} on stdout, exit 2; success exit 0 with strict JSON
 *    (allow_nan=False); internal exceptions use the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: dict index lookup (O(n)); distance mode is a full (n+1)x(m+1)
 *    Levenshtein DP with backpointers, additive finite costs (no probabilities or
 *    log domain). Tie-breaking: match, substitute, delete, insert in that fixed
 *    order; smallest i,j by the ascending loop; no RNG. O(n*m) time and space,
 *    (n+1)*(m+1)<=max_cells; caps above.
 * 7. Simplifications: no phonetic feature distances, no many-to-many or
 *    weighted finite-state transducer alignment, no substitution matrix supplied
 *    per phone pair (only a scalar substitute cost), no pronunciation model.
 */
static inline int mulib_phoneme_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"indices\"), \"params.mode\", 32)\n"
        "    if mode not in (\"indices\", \"counts\", \"distance\"): die(\"params.mode unsupported\")\n"
        "    oov = text(p.get(\"oov\", \"error\"), \"params.oov\", 16)\n"
        "    if oov not in (\"error\", \"skip\", \"index\"): die(\"params.oov unsupported\")\n"
        "    mphones = integ(p.get(\"max_phones\", 4096), \"params.max_phones\", 1, 4096)\n"
        "    minv = integ(p.get(\"max_inventory\", 512), \"params.max_inventory\", 1, 512)\n"
        "    mref = integ(p.get(\"max_reference\", 4096), \"params.max_reference\", 1, 4096)\n"
        "    mcells = integ(p.get(\"max_cells\", 250000), \"params.max_cells\", 1, 1000000)\n"
        "    phones = strs(r[\"phones\"] if \"phones\" in r else die(\"missing phones\"), \"phones\", mphones, 64)\n"
        "    if not phones: die(\"phones must be non-empty\")\n"
        "    inv = strs(r[\"inventory\"] if \"inventory\" in r else die(\"missing inventory\"), \"inventory\", minv, 64)\n"
        "    if not inv or len(set(inv)) != len(inv): die(\"inventory must be non-empty and unique\")\n"
        "    pos = {s: i for i, s in enumerate(inv)}\n"
        "    oovidx = integ(p.get(\"oov_index\", len(inv)), \"params.oov_index\", 0, 1000000)\n"
        "    indices, kept = [], []\n"
        "    for x in phones:\n"
        "        if x in pos: indices.append(pos[x]); kept.append(x)\n"
        "        elif oov == \"error\": die(\"phone not in inventory: \" + x)\n"
        "        elif oov == \"index\": indices.append(oovidx); kept.append(x)\n"
        "    if mode == \"indices\": emit(indices)\n"
        "    elif mode == \"counts\":\n"
        "        counts = {}\n";
    static const char p1[] =
        "        for i in indices: counts[str(i)] = counts.get(str(i), 0) + 1\n"
        "        emit({\"indices\": indices, \"counts\": counts, \"length\": len(indices)})\n"
        "    else:\n"
        "        ref = strs(p.get(\"reference\", []), \"params.reference\", mref, 64)\n"
        "        costs = obj(p.get(\"costs\", {}), \"params.costs\")\n"
        "        ci = num(costs.get(\"insert\", 1.0), \"insert cost\", 0.0, 1e6)\n"
        "        cd = num(costs.get(\"delete\", 1.0), \"delete cost\", 0.0, 1e6)\n"
        "        csub = num(costs.get(\"substitute\", 1.0), \"substitute cost\", 0.0, 1e6)\n"
        "        a, b = kept, ref\n"
        "        if (len(a) + 1) * (len(b) + 1) > mcells: die(\"alignment DP too large\")\n"
        "        D = [[0.0] * (len(b) + 1) for _ in range(len(a) + 1)]\n"
        "        Ch = [[\"\"] * (len(b) + 1) for _ in range(len(a) + 1)]\n"
        "        for i in range(1, len(a) + 1): D[i][0], Ch[i][0] = D[i - 1][0] + cd, \"delete\"\n"
        "        for j in range(1, len(b) + 1): D[0][j], Ch[0][j] = D[0][j - 1] + ci, \"insert\"\n"
        "        for i in range(1, len(a) + 1):\n"
        "            for j in range(1, len(b) + 1):\n"
        "                sub = D[i - 1][j - 1] + (0.0 if a[i - 1] == b[j - 1] else csub)\n"
        "                dele, ins = D[i - 1][j] + cd, D[i][j - 1] + ci\n"
        "                best = min(sub, dele, ins)\n"
        "                Ch[i][j] = \"match\" if sub == best and a[i - 1] == b[j - 1] else (\n"
        "                    \"substitute\" if sub == best else (\"delete\" if dele == best else \"insert\"))\n"
        "                D[i][j] = best\n"
        "        i, j, ops = len(a), len(b), []\n"
        "        while i or j:\n"
        "            op = Ch[i][j]\n"
        "            if op in (\"match\", \"substitute\"): ops.append([op, a[i - 1], b[j - 1]]); i -= 1; j -= 1\n"
        "            elif op == \"delete\": ops.append([op, a[i - 1], \"\"]); i -= 1\n"
        "            else: ops.append([op, \"\", b[j - 1]]); j -= 1\n"
        "        emit({\"indices\": indices, \"distance\": D[len(a)][len(b)], \"operations\": list(reversed(ops))})\n"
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
