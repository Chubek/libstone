#ifndef MULIB_PARAPHRASE_H
#define MULIB_PARAPHRASE_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_paraphrase_run: bounded deterministic rewrite-based paraphrase
 * generation and scoring from request-supplied phrase/synonym tables.
 * Request (JSON object):
 *   model: required, path to JSON or inline object with phrases:
 *     {"multi word phrase":"replacement"}, synonyms: {"word":"replacement"},
 *     optional weights: {"phrase or word":float}; keys are lower-cased;
 *     file cap 1048576 bytes.
 *   text: str, required, <=8192 code points (generation: <=256 tokens).
 *   options: object, optional (original generation-parameter field); params is
 *     an alias that overrides options; unknown keys are rejected:
 *     mode: "generate" (default), "detail", "score".
 *     num_return_sequences: int 1..8 (default 1); max_length: int 1..2048
 *       (default 128) tokens; do_sample: bool (default false);
 *       temperature: float 0.1..4 (default 1); top_k: int 1..64 (default 4,
 *       sampling pool); seed: int 0..2147483647 (default 0, local RNG only);
 *       num_beams: int 1..16 (default 4); max_candidates: int 1..256
 *       (default 64); min_overlap: float 0..1 (default 0);
 *       phrase_weight / synonym_weight: float 0..100 (defaults 1.0 / 0.5).
 *   candidates: list[str], required for mode "score" (1..256 items).
 * Response: "generate" -> list[str] of paraphrases (baseline shape);
 *   "detail" -> {paraphrases, candidates:[{text,score,overlap,weight_sum,
 *   length}], candidate_count, source, tokens, options}; "score" -> list of
 *   {text, score, overlap} for supplied candidates.
 * Errors: invalid request, unknown option or cap violation -> exactly
 *   {"error":"<short msg>"} on stdout and sys.exit(2); unexpected internal
 *   errors use the same stable form. Success -> 0 and strict JSON
 *   (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, random, unicodedata, collections).
 *   No transformers/torch.
 * Algorithm: tokenize with r"\w+|[^\w\s]"; at each token position the options
 *   are identity, a whole phrase substitution (longest phrase token span) or a
 *   synonym substitution, each carrying the supplied weight. A bounded beam DP
 *   keeps num_beams partial states (highest accumulated weight, lexical tie)
 *   and yields <= max_candidates distinct candidates. Each candidate is scored
 *   score = 0.6*wsum/(wsum+1) + 0.4*Jaccard(source,candidate lower-cased token
 *   sets) - 0.01*|length difference|; candidates below min_overlap or above
 *   max_length are dropped. Deterministic mode returns the top
 *   num_return_sequences by (-score, text); do_sample draws without replacement
 *   from the top_k pool with probability exp((score-max_score)/temperature)
 *   using random.Random(seed), padding cyclically if the pool is small.
 *   Detokenization inserts spaces except before ,.;:!?)]}% and after ([{.
 *   Complexity O(tokens*num_beams*substitutions_per_position + C log C),
 *   C <= 256; caps: 256 generation tokens, 2048 score tokens, 4096 table
 *   entries, 8-token phrases, 2e6 beam expansions. Deterministic: local seeded
 *   RNG only, stable tie-breaking, no global random state.
 * Simplifications: NOT an encoder-decoder or Transformer generation. No neural
 *   model, vocabulary logits, beam search over tokens, learned LM scoring,
 *   tokenizer, or HF generate arguments beyond those listed. Rewrites come only
 *   from the request-supplied tables, ranking is the lexical score above, and
 *   detokenization is a rule rather than the inverse of a tokenizer. "model" is
 *   a JSON rewrite table, not a HuggingFace model id. Only the baseline request
 *   names and list[str] response shape are preserved; no claim of equivalence.
 */
static inline int mulib_paraphrase_run(int input, int output)
{
    if (input < 3 || output < 3 || input == output) return EINVAL;
    static char program_0[] =
        "import io, json, sys, math, unicodedata, re, os\n"

        "from collections import Counter\n"

        "\n"

        "CAP_CHARS = 65536\n"

        "\n"

        "class _Bad(Exception):\n"

        "    pass\n"

        "\n"

        "def _fail(msg):\n"

        "    raise _Bad(str(msg))\n"

        "\n"

        "def _plain(x):\n"

        "    if isinstance(x, (list, tuple)):\n"

        "        return [_plain(v) for v in x]\n"

        "    if isinstance(x, dict):\n"

        "        return {str(k): _plain(v) for k, v in x.items()}\n"

        "    if isinstance(x, float):\n"

        "        if not math.isfinite(x):\n"

        "            _fail(\"non-finite result\")\n"

        "        return float(x)\n"

        "    if isinstance(x, (int, str, bool)) or x is None:\n"

        "        return x\n"

        "    _fail(\"non-serializable result\")\n"

        "\n"

        "def _write(obj):\n"

        "    buf = io.StringIO()\n"

        "    json.dump(_plain(obj), buf, allow_nan=False, sort_keys=True,\n"

        "              separators=(\",\", \":\"), default=lambda x: x.item())\n"

        "    sys.stdout.write(buf.getvalue())\n"

        "    sys.stdout.flush()\n"

        "\n"

        "def _root(r):\n"

        "    p = r.get(\"params\", {})\n"

        "    if p is None:\n"

        "        p = {}\n"

        "    if not isinstance(p, dict):\n"

        "        _fail(\"params must be an object\")\n"

        "    return p\n"

        "\n"

        "def _opt(r, name, default=None):\n"

        "    p = _root(r)\n"

        "    if name in p:\n"

        "        return p[name]\n"

        "    return r.get(name, default)\n"

        "\n"

        "def _str(x, what, lo=0, hi=CAP_CHARS):\n"

        "    if not isinstance(x, str):\n"

        "        _fail(what + \" must be a string\")\n"

        "    if len(x) < lo or len(x) > hi:\n"

        "        _fail(what + \" length out of range\")\n"

        "    return x\n"

        "\n"

        "def _int(x, what, lo, hi):\n"

        "    if isinstance(x, bool) or not isinstance(x, int):\n"

        "        _fail(what + \" must be an integer\")\n"

        "    if x < lo or x > hi:\n"

        "        _fail(what + \" out of range\")\n"

        "    return x\n"

        "\n"

        "def _num(x, what, lo, hi):\n"

        "    if isinstance(x, bool) or not isinstance(x, (int, float)):\n"

        "        _fail(what + \" must be a number\")\n"

        "    x = float(x)\n"

        "    if not math.isfinite(x) or x < lo or x > hi:\n"

        "        _fail(what + \" out of range\")\n"

        "    return x\n"

        "\n"

        "def _bool(x, what):\n"

        "    if not isinstance(x, bool):\n"

        "        _fail(what + \" must be a boolean\")\n"

        "    return x\n"

        "\n"

        "def _list(x, what, lo=0, hi=100000):\n"

        "    if not isinstance(x, list):\n"

        "        _fail(what + \" must be a list\")\n"

        "    if len(x) < lo or len(x) > hi:\n"

        "        _fail(what + \" length out of range\")\n"

        "    return x\n"

        "\n"

        "def _dict(x, what):\n"

        "    if not isinstance(x, dict):\n"

        "        _fail(what + \" must be an object\")\n"

        "    return x\n"

        "\n"

        "def _enum(x, what, choices):\n"

        "    if not isinstance(x, str) or x not in choices:\n"

        "        _fail(what + \" must be one of \" + \"/\".join(sorted(choices)))\n"

        "    return x\n"

        "\n"

        "def _norm_form(x):\n"

        "    f = _enum(x, \"normalize\", (\"none\", \"NFC\", \"NFD\", \"NFKC\", \"NFKD\",\n"

        "                              \"nfc\", \"nfd\", \"nfkc\", \"nfkd\"))\n"

        "    return \"none\" if f == \"none\" else f.upper()\n"

        "\n"

        "def _apply_norm(s, form):\n"

        "    return unicodedata.normalize(form, s) if form != \"none\" else s\n"

        "\n"

        "def _check_text(s, what, cap=CAP_CHARS):\n"

        "    _str(s, what, 0, cap)\n"

        "    try:\n"

        "        s.encode(\"utf-8\")\n"

        "    except UnicodeEncodeError:\n"

        "        _fail(what + \" contains unpaired surrogates\")\n"

        "    return s\n"

        "\n"

        "def _tokens(s, kind):\n"

        "    if kind == \"word\":\n"

        "        return re.findall(r\"\\w+|[^\\w\\s]\", s)\n"

        "    if kind == \"whitespace\":\n"

        "        return s.split()\n"

        "    if kind == \"characters\":\n"

        "        return [c for c in s if not c.isspace()]\n"

        "    _fail(\"unknown pre_tokenizer\")\n"

        "\n"

        "def _read_model(r, key=\"model\", cap=1048576):\n"

        "    m = r.get(key)\n"

        "    if m is None:\n"

        "        _fail(key + \" is required\")\n"

        "    if isinstance(m, str):\n"

        "        try:\n"

        "            if os.stat(m).st_size > cap:\n"

        "                _fail(key + \" file too large\")\n"

        "            with open(m, \"r\", encoding=\"utf-8\") as f:\n";
    static char program_1[] =
        "                data = f.read(cap + 1)\n"

        "        except OSError:\n"

        "            _fail(\"cannot read \" + key)\n"

        "        if len(data) > cap:\n"

        "            _fail(key + \" file too large\")\n"

        "        try:\n"

        "            m = json.loads(data)\n"

        "        except Exception:\n"

        "            _fail(key + \" is not valid JSON\")\n"

        "    elif isinstance(m, dict):\n"

        "        if len(json.dumps(m)) > cap:\n"

        "            _fail(key + \" object too large\")\n"

        "    else:\n"

        "        _fail(key + \" must be a path or an object\")\n"

        "    return m\n"

        "\n"

        "MAX_CHARS = 8192\n"

        "MAX_TOKENS = 2048\n"

        "MAX_TABLE = 4096\n"

        "MAX_PHRASE_TOKENS = 8\n"

        "MAX_CANDIDATES = 256\n"

        "MAX_GEN_TOKENS = 256\n"

        "MAX_WORK = 2000000\n"

        "TOKEN_RE = re.compile(r\"\\w+|[^\\w\\s]\")\n"

        "NO_SPACE_BEFORE = set(\",.;:!\?)]}%\")\n"

        "NO_SPACE_AFTER = set(\"([{\")\n"

        "OPTION_KEYS = set((\"num_return_sequences\", \"max_length\", \"do_sample\", \"temperature\",\n"

        "                   \"top_k\", \"seed\", \"num_beams\", \"max_candidates\", \"min_overlap\",\n"

        "                   \"mode\", \"phrase_weight\", \"synonym_weight\"))\n"

        "\n"

        "def _table(raw, what, limit):\n"

        "    if not isinstance(raw, dict):\n"

        "        _fail(what + \" must be an object\")\n"

        "    if len(raw) > limit:\n"

        "        _fail(what + \" exceeds cap\")\n"

        "    out = {}\n"

        "    for k, v in raw.items():\n"

        "        _str(k, what + \" key\", 1, 128)\n"

        "        _str(v, what + \" value\", 1, 128)\n"

        "        out[k.lower()] = v\n"

        "    return out\n"

        "\n"

        "def _options(r):\n"

        "    raw = r.get(\"options\", {})\n"

        "    if raw is None:\n"

        "        raw = {}\n"

        "    if not isinstance(raw, dict):\n"

        "        _fail(\"options must be an object\")\n"

        "    p = _root(r)\n"

        "    o = dict(raw)\n"

        "    o.update(p)\n"

        "    for k in o:\n"

        "        if k not in OPTION_KEYS:\n"

        "            _fail(\"unknown option: \" + str(k)[:40])\n"

        "    return o\n"

        "\n"

        "def _detokenize(tokens):\n"

        "    out = \"\"\n"

        "    for t in tokens:\n"

        "        if out and not (t and t[0] in NO_SPACE_BEFORE) and out[-1] not in NO_SPACE_AFTER:\n"

        "            out += \" \"\n"

        "        out += t\n"

        "    return out\n"

        "\n"

        "def _score(cand, src, wsum):\n"

        "    a, b = set(cand), set(src)\n"

        "    overlap = len(a & b) / len(a | b) if a or b else 1.0\n"

        "    s = 0.6 * (wsum / (wsum + 1.0)) + 0.4 * overlap - 0.01 * abs(len(cand) - len(src))\n"

        "    return s, overlap\n"

        "\n"

        "def _substitutions(tokens, phrases, synonyms, weights, pw, sw):\n"

        "    n = len(tokens)\n"

        "    low = [t.lower() for t in tokens]\n"

        "    phrase_map = {}\n"

        "    for key, val in sorted(phrases.items()):\n"

        "        k = tuple(key.split())\n"

        "        if len(k) > MAX_PHRASE_TOKENS:\n"

        "            _fail(\"phrase exceeds cap\")\n"

        "        phrase_map[k] = (tuple(val.split()), weights.get(key, pw))\n"

        "    opts = [[] for _ in range(n)]\n"

        "    for i in range(n):\n"

        "        for k, (rep, w) in phrase_map.items():\n"

        "            if tuple(low[i:i + len(k)]) == k:\n"

        "                opts[i].append((len(k), rep, _num(w, \"phrase weight\", 0.0, 100.0)))\n"

        "        key = low[i]\n"

        "        if key in synonyms:\n"

        "            rep = tuple(synonyms[key].split())\n"

        "            w = _num(weights.get(key, sw), \"synonym weight\", 0.0, 100.0)\n"

        "            opts[i].append((1, rep, w))\n"

        "        opts[i].sort(key=lambda x: (-x[0], x[1], x[2]))\n"

        "    return opts\n"

        "\n"

        "def _enumerate(tokens, opts, beams, cap):\n"

        "    n = len(tokens)\n"

        "    states = [(0, 0.0, (), ())]  # (position, weight, new tokens, substitution keys)\n"

        "    finals, work = [], 0\n"

        "    for step in range(n + 1):\n"

        "        if not states:\n"

        "            break\n"

        "        states = sorted(states, key=lambda s: (-s[1], s[2]))[:beams]\n"

        "        nxt, done = [], []\n"

        "        for pos, w, out, keys in states:\n"

        "            if pos >= n:\n"

        "                done.append((w, out, keys))\n"

        "                continue\n";
    static char program_2[] =
        "            nxt.append((pos + 1, w, out + (tokens[pos],), keys))\n"

        "            for size, rep, weight in opts[pos]:\n"

        "                if pos + size <= n:\n"

        "                    nxt.append((pos + size, w + weight, out + rep,\n"

        "                                keys + (\" \".join(tokens[pos:pos + size]).lower(),)))\n"

        "            work += 1 + len(opts[pos])\n"

        "            if work > MAX_WORK:\n"

        "                _fail(\"candidate search cap exceeded\")\n"

        "        finals.extend(done)\n"

        "        states = nxt\n"

        "        if len(finals) > cap * 4:\n"

        "            break\n"

        "    finals.extend((w, out, keys) for pos, w, out, keys in states if pos >= n)\n"

        "    uniq = {}\n"

        "    for w, out, keys in finals:\n"

        "        if out not in uniq or (w, keys) > (uniq[out][0], uniq[out][1]):\n"

        "            uniq[out] = (w, keys)\n"

        "    return [(list(out), w) for out, (w, keys) in uniq.items()][:cap]\n"

        "\n"

        "def _run(r):\n"

        "    import random\n"

        "    o = _options(r)\n"

        "    mode = _enum(o.get(\"mode\", \"generate\"), \"mode\", (\"generate\", \"detail\", \"score\"))\n"

        "    num = _int(o.get(\"num_return_sequences\", 1), \"num_return_sequences\", 1, 8)\n"

        "    maxlen = _int(o.get(\"max_length\", 128), \"max_length\", 1, MAX_TOKENS)\n"

        "    sample = _bool(o.get(\"do_sample\", False), \"do_sample\")\n"

        "    temp = _num(o.get(\"temperature\", 1.0), \"temperature\", 0.1, 4.0)\n"

        "    top_k = _int(o.get(\"top_k\", 4), \"top_k\", 1, 64)\n"

        "    seed = _int(o.get(\"seed\", 0), \"seed\", 0, 2147483647)\n"

        "    beams = _int(o.get(\"num_beams\", 4), \"num_beams\", 1, 16)\n"

        "    cap = _int(o.get(\"max_candidates\", 64), \"max_candidates\", 1, MAX_CANDIDATES)\n"

        "    minov = _num(o.get(\"min_overlap\", 0.0), \"min_overlap\", 0.0, 1.0)\n"

        "    pw = _num(o.get(\"phrase_weight\", 1.0), \"phrase_weight\", 0.0, 100.0)\n"

        "    sw = _num(o.get(\"synonym_weight\", 0.5), \"synonym_weight\", 0.0, 100.0)\n"

        "    m = _read_model(r)\n"

        "    if not isinstance(m, dict):\n"

        "        _fail(\"model must be an object\")\n"

        "    phrases = _table(m.get(\"phrases\", {}), \"phrases\", MAX_TABLE)\n"

        "    synonyms = _table(m.get(\"synonyms\", {}), \"synonyms\", MAX_TABLE)\n"

        "    raw_w = m.get(\"weights\", {})\n"

        "    if not isinstance(raw_w, dict):\n"

        "        _fail(\"weights must be an object\")\n"

        "    if len(raw_w) > MAX_TABLE:\n"

        "        _fail(\"weights exceeds cap\")\n"

        "    weights = {}\n"

        "    for k, v in raw_w.items():\n"

        "        _str(k, \"weights key\", 1, 128)\n"

        "        weights[k.lower()] = _num(v, \"weight\", 0.0, 100.0)\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_CHARS), \"text\")\n"

        "    tokens = [g.group() for g in TOKEN_RE.finditer(text)]\n"

        "    if len(tokens) > MAX_TOKENS:\n"

        "        _fail(\"token cap exceeded\")\n"

        "    if mode != \"score\" and len(tokens) > MAX_GEN_TOKENS:\n"

        "        _fail(\"text exceeds generation token cap\")\n"

        "    if mode == \"score\":\n"

        "        cands = _list(r.get(\"candidates\"), \"candidates\", 1, MAX_CANDIDATES)\n"

        "        out = []\n"

        "        for c in cands:\n"

        "            _check_text(_str(c, \"candidate\", 0, MAX_CHARS), \"candidate\")\n"

        "            t = [g.group() for g in TOKEN_RE.finditer(c)]\n"

        "            if len(t) > MAX_TOKENS or len(t) > maxlen:\n"

        "                _fail(\"candidate too long\")\n"

        "            s, ov = _score([x.lower() for x in t], [x.lower() for x in tokens], 0.0)\n"

        "            out.append({\"text\": c, \"score\": s, \"overlap\": ov})\n"

        "        return out\n"

        "    opts = _substitutions(tokens, phrases, synonyms, weights, pw, sw)\n"

        "    cands = []\n"

        "    for ct, w in _enumerate(tokens, opts, beams, cap):\n"

        "        if len(ct) > maxlen:\n"

        "            continue\n"

        "        low = [x.lower() for x in ct]\n"

        "        s, ov = _score(low, [x.lower() for x in tokens], w)\n";
    static char program_3[] =
        "        if ov < minov:\n"

        "            continue\n"

        "        cands.append({\"text\": _detokenize(ct), \"score\": s, \"overlap\": ov,\n"

        "                      \"weight_sum\": w, \"length\": len(ct)})\n"

        "    cands.sort(key=lambda c: (-c[\"score\"], c[\"text\"]))\n"

        "    if not cands:\n"

        "        _fail(\"no candidates satisfy constraints\")\n"

        "    pool = cands[:top_k] if sample else cands\n"

        "    if sample:\n"

        "        rng = random.Random(seed)\n"

        "        vals = [math.exp((c[\"score\"] - pool[0][\"score\"]) / temp) for c in pool]\n"

        "        picks, indices, order = [], list(range(len(pool))), list(range(len(pool)))\n"

        "        while indices and len(picks) < num:\n"

        "            total = sum(vals[i] for i in indices)\n"

        "            u = rng.random() * total\n"

        "            chosen, acc = indices[-1], 0.0\n"

        "            for i in indices:\n"

        "                acc += vals[i]\n"

        "                if acc >= u:\n"

        "                    chosen = i\n"

        "                    break\n"

        "            picks.append(pool[chosen])\n"

        "            indices.remove(chosen)\n"

        "        while len(picks) < num:\n"

        "            picks.append(pool[order[len(picks) % len(pool)]])\n"

        "        chosen = picks\n"

        "    else:\n"

        "        chosen = pool[:num]\n"

        "        while len(chosen) < num:\n"

        "            chosen.append(pool[len(chosen) % len(pool)])\n"

        "    result = [c[\"text\"] for c in chosen]\n"

        "    if mode == \"generate\":\n"

        "        return result\n"

        "    return {\"paraphrases\": result, \"candidates\": cands,\n"

        "            \"candidate_count\": len(cands), \"source\": text, \"tokens\": len(tokens),\n"

        "            \"options\": {\"num_return_sequences\": num, \"max_length\": maxlen,\n"

        "                        \"do_sample\": sample, \"temperature\": temp, \"top_k\": top_k,\n"

        "                        \"seed\": seed, \"num_beams\": beams, \"max_candidates\": cap,\n"

        "                        \"min_overlap\": minov, \"phrase_weight\": pw,\n"

        "                        \"synonym_weight\": sw}}\n"

        "\n"

        "def _main():\n"

        "    try:\n"

        "        try:\n"

        "            r = json.load(sys.stdin)\n"

        "        except Exception:\n"

        "            _fail(\"invalid JSON request\")\n"

        "        if not isinstance(r, dict):\n"

        "            _fail(\"request must be an object\")\n"

        "        res = _run(r)\n"

        "        _write(res)\n"

        "        return 0\n"

        "    except _Bad as e:\n"

        "        _write({\"error\": str(e)[:160]})\n"

        "        return 2\n"

        "    except Exception:\n"

        "        _write({\"error\": \"internal error\"})\n"

        "        return 2\n"

        "\n"

        "sys.exit(_main())\n";
    char program[12433 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    memcpy(program + off, program_2, sizeof(program_2) - 1); off += sizeof(program_2) - 1;
    memcpy(program + off, program_3, sizeof(program_3) - 1); off += sizeof(program_3) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
