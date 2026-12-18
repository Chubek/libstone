#ifndef MULIB_IPA_H
#define MULIB_IPA_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: Unicode IPA grapheme segmentation, optionally as a supplied-lexicon
 *    minimum-segment dynamic program.
 * 2. Request: {"text":str (IPA transcription, non-empty, <=max_chars)}, optional
 *    "params":{"mode":"tokenize"|"count" (default tokenize), "inventory":[str]
 *    (optional segment lexicon), "keep_unknown":bool(false),
 *    "normalize":"NFC"|"NFD"|"none" (NFC), "max_chars":int 1..20000 (20000),
 *    "max_inventory":int 1..4096 (1024)}. Inventory segments <=16 chars.
 * 3. Response: tokenize -> [seg str] (ipatok-style segment list); count ->
 *    {"segments":[str],"counts":{seg:int},"length":int}.
 * 4. Errors: bad/oversized request or unsatisfiable segmentation -> exactly
 *    {"error":"..."} on stdout, exit 2; success exit 0 with strict JSON
 *    (allow_nan=False); internal exceptions use the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math, unicodedata); POSIX batch
 *    backend mulib_nlp_process.
 * 6. Algorithm: default mode groups each IPA letter (Latin, Latin Extended,
 *    IPA Extensions, Phonetic Extensions) with following combining diacritics,
 *    modifier letters and tie/length marks; other characters are dropped unless
 *    keep_unknown. With inventory, dp[i]=1+min dp[i+len(w)] over lexicon matches
 *    at i (Viterbi/min-cost DP, O(|text|*|inventory|*|w|) time, O(|text|+|inventory|)
 *    space), ties broken by longest then lexicographically smallest segment.
 *    No log domain (integer additive costs), no RNG; caps above.
 * 7. Simplifications: ipatok's exact IPA table and ligature/tie-bar handling are
 *    approximated by Unicode categories/ranges; no syllabification, no phonetic
 *    feature extraction, no canonical IPA validation, no affricate phoneme
 *    reinterpretation; no hidden lexicon or training data.
 */
static inline int mulib_ipa_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"tokenize\"), \"params.mode\", 32)\n"
        "    if mode not in (\"tokenize\", \"count\"): die(\"params.mode unsupported\")\n"
        "    mc = integ(p.get(\"max_chars\", 20000), \"params.max_chars\", 1, 20000)\n"
        "    mi = integ(p.get(\"max_inventory\", 1024), \"params.max_inventory\", 1, 4096)\n"
        "    keep = p.get(\"keep_unknown\", False)\n"
        "    if not isinstance(keep, bool): die(\"params.keep_unknown must be bool\")\n"
        "    norm = text(p.get(\"normalize\", \"NFC\"), \"params.normalize\", 8)\n"
        "    if norm not in (\"NFC\", \"NFD\", \"none\"): die(\"params.normalize unsupported\")\n"
        "    s = text(r[\"text\"] if \"text\" in r else die(\"missing text\"), \"text\", mc)\n"
        "    if not s: die(\"text must be non-empty\")\n"
        "    import unicodedata\n"
        "    if norm != \"none\": s = unicodedata.normalize(norm, s)\n"
        "    if len(s) > mc: die(\"text too long after normalization\")\n"
        "    inv = p.get(\"inventory\")\n"
        "    if inv is not None:\n"
        "        inv = strs(inv, \"params.inventory\", mi, 16)\n"
        "        if not inv or any(not x for x in inv): die(\"inventory must be non-empty strings\")\n"
        "        words = sorted(set(inv), key=lambda x: (-len(x), x))\n"
        "        n = len(s)\n"
        "        NEG = 10 ** 9\n"
        "        dp = [NEG] * (n + 1); dp[n] = 0\n"
        "        nxt = [None] * (n + 1)\n"
        "        for i in range(n - 1, -1, -1):\n"
        "            best, arg = NEG, None\n"
        "            for w in words:\n"
        "                if s.startswith(w, i) and dp[i + len(w)] + 1 < best:\n";
    static const char p1[] =
        "                    best, arg = dp[i + len(w)] + 1, w\n"
        "            if keep and dp[i + 1] + 1 < best: best, arg = dp[i + 1] + 1, s[i]\n"
        "            if arg is not None: dp[i], nxt[i] = best, arg\n"
        "        segs, i, steps = [], 0, 0\n"
        "        while i < n and dp[i] < NEG and steps <= n:\n"
        "            w = nxt[i]; segs.append(w); i += len(w); steps += 1\n"
        "        if i < n: die(\"text cannot be segmented\")\n"
        "    else:\n"
        "        def base(ch):\n"
        "            c = ord(ch)\n"
        "            return unicodedata.category(ch).startswith(\"L\") and (\n"
        "                0x0061 <= c <= 0x007A or 0x00C0 <= c <= 0x024F or\n"
        "                0x0250 <= c <= 0x02AF or 0x1D00 <= c <= 0x1D7F)\n"
        "        def attach(ch):\n"
        "            c = ord(ch)\n"
        "            return unicodedata.combining(ch) > 0 or 0x02B0 <= c <= 0x02FF or c in (0x203F, 0x2040)\n"
        "        segs, cur = [], \"\"\n"
        "        for ch in s:\n"
        "            if base(ch):\n"
        "                if cur: segs.append(cur)\n"
        "                cur = ch\n"
        "            elif attach(ch) and cur: cur += ch\n"
        "            elif keep:\n"
        "                if cur: segs.append(cur); cur = \"\"\n"
        "                segs.append(ch)\n"
        "        if cur: segs.append(cur)\n"
        "    if mode == \"tokenize\":\n"
        "        emit(segs)\n"
        "    else:\n"
        "        counts = {}\n"
        "        for x in segs: counts[x] = counts.get(x, 0) + 1\n"
        "        emit({\"segments\": segs, \"counts\": counts, \"length\": len(segs)})\n"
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
