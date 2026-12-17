#ifndef MULIB_METAPHOR_H
#define MULIB_METAPHOR_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_metaphor_run: score tokens for metaphoricity from request-supplied cue
 * weights and return token-classification-style aggregated entities.
 * Request (JSON object):
 *   model: required, path to JSON or inline object with cues: {token:weight},
 *     optional suppressors: {token:weight}, bias (default -1.0), threshold
 *     (default 0.5), label (default "METAPHOR"); file cap 1048576 bytes.
 *   text: str, required, <=65536 code points.
 *   params (object, optional; options may also be top-level):
 *     mode: "entities" (default), "tokens", "detail".
 *     threshold: float 0..1 (default model's or 0.5); bias: float -100..100;
 *       window: int 0..8 (default 0); context_weight: float 0..4 (default 0.5);
 *       top_k: int 1..256 (default 64); aggregation: "simple" (default, merge
 *       contiguous qualifying tokens), "none" (one entity per token).
 *     normalize: "none" (default), NFC/NFD/NFKC/NFKD; lowercase: bool (default
 *       false); case_insensitive: bool (default true, cue keys are lower-cased);
 *       cues: object overriding model.cues; label: str 1..64.
 * Response: "entities" -> list of {entity_group, score, word, start, end}
 *   (baseline shape: list of token-classification entity objects); "tokens"
 *   -> list of {token, start, end, score, label}; "detail" -> {entities, tokens,
 *   threshold, window, context_weight, bias, label, aggregation, top_k,
 *   cue_count, normalize, lowercase, case_insensitive, text_length}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No transformers.
 * Algorithm: normalize/lowercase, tokenize with re.findall-style
 *   r"\w+|[^\w\s]" matches over the (possibly transformed) text. Each token has
 *   v = cues[token] - suppressors[token] (0 if absent);
 *   z = bias + v + context_weight * sum over d=1..window of
 *   (v[i-d] + v[i+d])/d; score = sigmoid(clamp(z,-60,60)). Tokens with
 *   score >= threshold are optionally merged into contiguous spans; entity score
 *   is the maximum token score, word/start/end come from the text slice and
 *   code-point offsets; entities are sorted by (-score, start) and truncated
 *   to top_k. Complexity O(tokens * window + tokens log tokens); caps: 65536
 *   chars, 4096 tokens, 16384 cues, 256 entities, window <= 8. Deterministic:
 *   no RNG, no seed, sigmoid is clipped so all outputs are finite.
 * Simplifications: NOT a transformers token-classification pipeline and no
 *   neural model, embeddings, contextual features or trained classifier; the
 *   "model" field is a request-supplied cue table. HF's aggregation_strategy
 *   "simple" merges same-entity adjacent tokens with score averaging; here
 *   merging is by score threshold with the maximum score. No subword token
 *   offsets, no label schema (LABEL_0/1), no confidence calibration, and
 *   offsets are code points of the normalized text, not bytes or original
 *   text when normalization is enabled. Only the baseline request names and
 *   list-of-entities response shape are preserved; no claim of equivalence.
 */
static inline int mulib_metaphor_run(int input, int output)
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

        "MAX_CHARS = 65536\n"

        "MAX_TOKENS = 4096\n"

        "MAX_CUES = 16384\n"

        "MAX_TOPK = 256\n"

        "TOKEN_RE = re.compile(r\"\\w+|[^\\w\\s]\")\n"

        "\n"

        "def _cue_map(raw, what, ci):\n"

        "    if not isinstance(raw, dict):\n"

        "        _fail(what + \" must be an object\")\n"

        "    if len(raw) > MAX_CUES:\n"

        "        _fail(what + \" exceeds cap\")\n"

        "    out = {}\n"

        "    for k, v in raw.items():\n"

        "        _str(k, what + \" key\", 1, 128)\n"

        "        out[k.lower() if ci else k] = _num(v, what + \" weight\", -100.0, 100.0)\n"

        "    return out\n"

        "\n"

        "def _sigmoid(z):\n"

        "    z = max(-60.0, min(60.0, z))\n"

        "    return 1.0 / (1.0 + math.exp(-z))\n"

        "\n"

        "def _entities(tokens, scores, threshold, label, text, aggregation, top_k):\n"

        "    hits = [i for i, s in enumerate(scores) if s >= threshold]\n"

        "    spans = []\n"

        "    if aggregation == \"simple\" and hits:\n"

        "        start = prev = hits[0]\n"

        "        for i in hits[1:]:\n"

        "            if i != prev + 1:\n"

        "                spans.append((start, prev + 1))\n"

        "                start = i\n"

        "            prev = i\n"

        "        spans.append((start, prev + 1))\n"

        "    else:\n"

        "        spans = [(i, i + 1) for i in hits]\n"

        "    out = []\n"

        "    for a, b in spans:\n"

        "        out.append({\"entity_group\": label,\n"

        "                    \"score\": max(scores[a:b]),\n"

        "                    \"word\": text[tokens[a][1]:tokens[b - 1][2]],\n"

        "                    \"start\": tokens[a][1], \"end\": tokens[b - 1][2]})\n"

        "    out.sort(key=lambda e: (-e[\"score\"], e[\"start\"]))\n"

        "    return out[:top_k]\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"entities\"), \"mode\", (\"entities\", \"tokens\", \"detail\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"none\"))\n"

        "    ci = _bool(_opt(r, \"case_insensitive\", True), \"case_insensitive\")\n"

        "    low = _bool(_opt(r, \"lowercase\", False), \"lowercase\")\n"

        "    window = _int(_opt(r, \"window\", 0), \"window\", 0, 8)\n"

        "    cw = _num(_opt(r, \"context_weight\", 0.5), \"context_weight\", 0.0, 4.0)\n"

        "    top_k = _int(_opt(r, \"top_k\", 64), \"top_k\", 1, MAX_TOPK)\n"

        "    agg = _enum(_opt(r, \"aggregation\", \"simple\"), \"aggregation\", (\"simple\", \"none\"))\n"

        "    m = _read_model(r)\n"

        "    if not isinstance(m, dict):\n"

        "        _fail(\"model must be an object\")\n"

        "    cues = _cue_map(_opt(r, \"cues\", m.get(\"cues\", {})), \"cues\", ci)\n"

        "    supp = _cue_map(m.get(\"suppressors\", {}), \"suppressors\", ci)\n"

        "    bias = _num(_opt(r, \"bias\", m.get(\"bias\", -1.0)), \"bias\", -100.0, 100.0)\n"

        "    label = _str(_opt(r, \"label\", m.get(\"label\", \"METAPHOR\")), \"label\", 1, 64)\n"

        "    thr = _num(_opt(r, \"threshold\", m.get(\"threshold\", 0.5)), \"threshold\", 0.0, 1.0)\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_CHARS), \"text\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    tokens = [(g.group(), g.start(), g.end()) for g in TOKEN_RE.finditer(text)]\n"

        "    if len(tokens) > MAX_TOKENS:\n"

        "        _fail(\"token cap exceeded\")\n"

        "    keys = [t[0].lower() if ci else t[0] for t in tokens]\n"

        "    vals = [cues.get(k, 0.0) - supp.get(k, 0.0) for k in keys]\n"

        "    scores = []\n"

        "    for i in range(len(tokens)):\n"

        "        z = bias + vals[i]\n"

        "        if window and cw:\n";
    static char program_2[] =
        "            for d in range(1, window + 1):\n"

        "                for j in (i - d, i + d):\n"

        "                    if 0 <= j < len(vals):\n"

        "                        z += cw * vals[j] / d\n"

        "        scores.append(_sigmoid(z))\n"

        "    ents = _entities(tokens, scores, thr, label, text, agg, top_k)\n"

        "    if mode == \"entities\":\n"

        "        return ents\n"

        "    per_token = [{\"token\": t[0], \"start\": t[1], \"end\": t[2],\n"

        "                  \"score\": scores[i], \"label\": label if scores[i] >= thr else \"O\"}\n"

        "                 for i, t in enumerate(tokens)]\n"

        "    if mode == \"tokens\":\n"

        "        return per_token\n"

        "    return {\"entities\": ents, \"tokens\": per_token, \"threshold\": thr,\n"

        "            \"window\": window, \"context_weight\": cw, \"bias\": bias,\n"

        "            \"label\": label, \"aggregation\": agg, \"top_k\": top_k,\n"

        "            \"cue_count\": len(cues), \"normalize\": norm, \"lowercase\": low,\n"

        "            \"case_insensitive\": ci, \"text_length\": len(text)}\n"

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
    char program[8137 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    memcpy(program + off, program_2, sizeof(program_2) - 1); off += sizeof(program_2) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
