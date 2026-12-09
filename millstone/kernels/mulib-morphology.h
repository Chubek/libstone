#ifndef MULIB_MORPHOLOGY_H
#define MULIB_MORPHOLOGY_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * 1. Purpose: deterministic rule/lexicon-based morphological feature analysis of
 *    whitespace-separated tokens.
 * 2. Request: {"model":object (or JSON string of that object), "text":str}.
 *    model: {"lexicon":{word:{feature:value}}, "rules":[{"suffix":str,
 *    "features":{feature:value}, "strip":int(0)}], "default":{feature:value}}.
 *    Optional "params":{"mode":"features"|"segments" (default features),
 *    "case_sensitive":bool(true), "longest_suffix":bool(true), "max_tokens":int
 *    1..1024 (512), "max_rules":int 1..8192 (1024)}. Suffixes non-empty <=64 chars,
 *    strip 0..64, <=64 features per bundle, weights not used.
 * 3. Response: features -> [{feature:value}] (spaCy morph.to_dict() compatible
 *    shape, one dict per token); segments -> {"analyses":[{feature:value}],
 *    "segments":[{"token","stem","suffix","source":"lexicon"|"rule"|"default"}]}.
 * 4. Errors: bad/oversized request -> exactly {"error":"..."} on stdout, exit 2;
 *    success exit 0 with strict JSON (allow_nan=False); internal exceptions use
 *    the same stable error object.
 * 5. Dependencies: Python stdlib (json, sys, math); POSIX batch backend
 *    mulib_nlp_process.
 * 6. Algorithm: lexicon lookup first, else longest-suffix match (or request order
 *    when longest_suffix=false), else default bundle; stem = token with the suffix
 *    and `strip` extra characters removed. Ties: (-suffix length, suffix, rule
 *    index) so rule order is stable; no backtracking or search. O(|tokens| *
 *    |rules| * |suffix|) time, O(|rules| + |tokens|) space; caps above. No RNG,
 *    no log-domain arithmetic (pure symbolic feature assignment).
 * 7. Simplifications: single suffix rule per token, no prefix/circumfix/infix or
 *    ordered rewrite cascades, no finite-state transducer composition, no
 *    lemmatisation beyond stem stripping, no statistical disambiguation, no
 *    spaCy pipeline or trained morphological analyser; no hidden training data.
 */
static inline int mulib_morphology_run(int input, int output)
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
        "    mode = text(p.get(\"mode\", \"features\"), \"params.mode\", 32)\n"
        "    if mode not in (\"features\", \"segments\"): die(\"params.mode unsupported\")\n"
        "    mt = integ(p.get(\"max_tokens\", 512), \"params.max_tokens\", 1, 1024)\n"
        "    mr = integ(p.get(\"max_rules\", 1024), \"params.max_rules\", 1, 8192)\n"
        "    cs = p.get(\"case_sensitive\", True)\n"
        "    longest = p.get(\"longest_suffix\", True)\n"
        "    if not isinstance(cs, bool) or not isinstance(longest, bool): die(\"params flags must be bool\")\n"
        "    s = text(r[\"text\"] if \"text\" in r else die(\"missing text\"), \"text\", 200000)\n"
        "    words = s.split()\n"
        "    if not words: die(\"text must contain tokens\")\n"
        "    if len(words) > mt: die(\"text too many tokens\")\n"
        "    for w in words: text(w, \"token\", 256)\n"
        "    m = r[\"model\"] if \"model\" in r else die(\"missing model\")\n"
        "    if isinstance(m, str):\n"
        "        try: m = json.loads(m)\n"
        "        except Exception: die(\"model string must be inline JSON rules\")\n"
        "    m = obj(m, \"model\")\n"
        "    def featdict(d, name):\n"
        "        d = obj(d, name)\n"
        "        if len(d) > 64: die(name + \" too large\")\n"
        "        out = {}\n"
        "        for k in sorted(d):\n"
        "            text(k, name + \" key\", 64)\n"
        "            out[k] = text(d[k], name + \" value\", 64)\n"
        "        return out\n"
        "    default = featdict(m.get(\"default\", {}), \"model.default\")\n"
        "    lex = obj(m.get(\"lexicon\", {}), \"model.lexicon\")\n"
        "    L = {}\n"
        "    for w in sorted(lex):\n"
        "        text(w, \"lexicon key\", 256)\n";
    static const char p1[] =
        "        L[w] = featdict(lex[w], \"lexicon entry\")\n"
        "    raw = seq(m.get(\"rules\", []), \"model.rules\", mr)\n"
        "    if len(raw) > mr: die(\"model.rules too many\")\n"
        "    rules = []\n"
        "    for i, e in enumerate(raw):\n"
        "        e = obj(e, \"rule\")\n"
        "        suf = text(e.get(\"suffix\", \"\"), \"suffix\", 64)\n"
        "        if not suf: die(\"suffix must be non-empty\")\n"
        "        strip = integ(e.get(\"strip\", 0), \"strip\", 0, 64)\n"
        "        rules.append((suf.lower() if not cs else suf, strip, featdict(e.get(\"features\", {}), \"features\"), i))\n"
        "    if longest: rules.sort(key=lambda x: (-len(x[0]), x[0], x[3]))\n"
        "    analyses, segments = [], []\n"
        "    for w in words:\n"
        "        key = w if cs else w.lower()\n"
        "\n"
        "        if key in L:\n"
        "            analyses.append(dict(L[key]))\n"
        "            segments.append({\"token\": w, \"stem\": w, \"suffix\": \"\", \"source\": \"lexicon\"})\n"
        "            continue\n"
        "        hit = None\n"
        "        for suf, strip, feats, i in rules:\n"
        "            if key.endswith(suf):\n"
        "                hit = (suf, strip, feats, i); break\n"
        "        if hit is None:\n"
        "            analyses.append(dict(default))\n"
        "            segments.append({\"token\": w, \"stem\": w, \"suffix\": \"\", \"source\": \"default\"})\n"
        "        else:\n"
        "            suf, strip, feats, i = hit\n"
        "            stem = w[:max(0, len(w) - len(suf) - strip)]\n"
        "            analyses.append(dict(feats))\n"
        "            segments.append({\"token\": w, \"stem\": stem, \"suffix\": suf, \"source\": \"rule\"})\n"
        "    if mode == \"features\":\n"
        "        emit(analyses)\n"
        "    else:\n"
        "        emit({\"analyses\": analyses, \"segments\": segments})\n"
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
