#ifndef MULIB_LEMMATIZER_H
#define MULIB_LEMMATIZER_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_lemmatizer_run: lexicon- and rule-driven lemmatization of tokenized text
 * using inflection data supplied entirely by the request.
 * Request (JSON object):
 *   model: required, path to JSON or inline object with lexicon:
 *     {word:lemma,...}, optional rules: [{suffix,replacement,min_stem}], and
 *     optional pos-sensitive keys "word/POS". A plain {word:lemma} object is
 *     also accepted; list-form [suffix,replacement,min_stem] rules are accepted.
 *     File cap 1048576 bytes.
 *   text: str, required, <=8192 code points.
 *   params (object, optional; options may also be top-level):
 *     mode: "lemmas" (default), "detail".
 *     tokenizer: "word" (default, re.findall(r"\w+|[^\w\s]")), "whitespace".
 *     normalize: "none" (default), NFC/NFD/NFKC/NFKD; lowercase: bool (default
 *       false); case_insensitive: bool (default true; lower-case lexicon lookup).
 *     lexicon: object (default none) merged over model.lexicon; rules: list
 *       overriding model.rules; pos: list[str] aligned with tokens, enabling
 *       "word/POS" keys (no POS tagging is performed).
 * Response: "lemmas" -> list[str] (baseline shape, one per token); "detail" ->
 *   {lemmas, tokens, sources, rules_applied, tokenizer, normalize, lowercase,
 *   case_insensitive, lexicon_size, rule_count, pos}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No spacy.
 * Algorithm: normalize/lowercase, tokenize, then per token try "token/POS"
 *   (when pos supplied), exact lexicon key, lower-cased lexicon key, longest
 *   matching suffix rule with min_stem guard, and finally the token itself.
 *   Sources are recorded as pos_lexicon/lexicon/rule/identity. Complexity
 *   O(tokens * (len(token) + rules)); caps: 8192 text chars, 4096 tokens,
 *   128 chars/token, 16384 lexicon entries, 256 rules. Deterministic: no RNG,
 *   longest rule with lexical tie-break, sorted lookups only.
 * Simplifications: NOT a spaCy pipeline. No statistical POS tagger, parser,
 *   morphology rules, lookup lemma tables, exception lists, or trained model;
 *   the "model" field is a request-supplied JSON lexicon/rule table, not an
 *   installed spaCy package. If pos is supplied it must align with the tokens
 *   produced here; unlisted tokens are returned unchanged. Only the baseline
 *   request names and list[str] response shape are preserved; no claim of
 *   equivalence to spaCy lemmas is made.
 */
static inline int mulib_lemmatizer_run(int input, int output)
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

        "MAX_TEXT = 8192\n"

        "MAX_TOKENS = 4096\n"

        "MAX_TOKEN = 128\n"

        "MAX_LEXICON = 16384\n"

        "MAX_RULES = 256\n"

        "\n"

        "def _lexicon(r, m):\n"

        "    if not isinstance(m, dict):\n"

        "        _fail(\"model must be an object\")\n"

        "    raw = m.get(\"lexicon\", m)\n"

        "    if not isinstance(raw, dict):\n"

        "        _fail(\"lexicon must be an object\")\n"

        "    lex = {}\n"

        "    for k, v in raw.items():\n"

        "        _str(k, \"lexicon key\", 1, MAX_TOKEN)\n"

        "        _str(v, \"lexicon value\", 0, MAX_TOKEN)\n"

        "        lex[k] = v\n"

        "    extra = _opt(r, \"lexicon\")\n"

        "    if extra is not None:\n"

        "        if not isinstance(extra, dict):\n"

        "            _fail(\"lexicon option must be an object\")\n"

        "        for k, v in extra.items():\n"

        "            _str(k, \"lexicon key\", 1, MAX_TOKEN)\n"

        "            _str(v, \"lexicon value\", 0, MAX_TOKEN)\n"

        "            lex[k] = v\n"

        "    if len(lex) > MAX_LEXICON:\n"

        "        _fail(\"lexicon exceeds cap\")\n"

        "    return lex\n"

        "\n"

        "def _rules(r, m):\n"

        "    raw = _opt(r, \"rules\", m.get(\"rules\", []))\n"

        "    _list(raw, \"rules\", 0, MAX_RULES)\n"

        "    out = []\n"

        "    for item in raw:\n"

        "        if isinstance(item, dict):\n"

        "            suf = _str(item.get(\"suffix\"), \"suffix\", 1, MAX_TOKEN)\n"

        "            rep = _str(item.get(\"replacement\", \"\"), \"replacement\", 0, MAX_TOKEN)\n"

        "            mn = _int(item.get(\"min_stem\", 0), \"min_stem\", 0, MAX_TOKEN)\n"

        "        elif isinstance(item, list) and len(item) in (2, 3):\n"

        "            suf = _str(item[0], \"suffix\", 1, MAX_TOKEN)\n"

        "            rep = _str(item[1], \"replacement\", 0, MAX_TOKEN)\n"

        "            mn = _int(item[2], \"min_stem\", 0, MAX_TOKEN) if len(item) == 3 else 0\n"

        "        else:\n"

        "            _fail(\"rule must be an object or a 2/3-element list\")\n"

        "        out.append((suf, rep, mn))\n"

        "    return out\n"

        "\n"

        "def _best_rule(w, rules):\n"

        "    picks = [(len(s), s, rep) for s, rep, mn in rules\n"

        "             if w.endswith(s) and len(w) - len(s) >= mn]\n"

        "    if not picks:\n"

        "        return None\n"

        "    _, s, rep = max(picks, key=lambda x: (x[0], x[1], x[2]))\n"

        "    return w[:-len(s)] + rep, s\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"lemmas\"), \"mode\", (\"lemmas\", \"detail\"))\n"

        "    tok = _enum(_opt(r, \"tokenizer\", \"word\"), \"tokenizer\", (\"word\", \"whitespace\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"none\"))\n"

        "    low = _bool(_opt(r, \"lowercase\", False), \"lowercase\")\n"

        "    ci = _bool(_opt(r, \"case_insensitive\", True), \"case_insensitive\")\n"

        "    m = _read_model(r)\n"

        "    lex = _lexicon(r, m)\n"

        "    rules = _rules(r, m)\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_TEXT), \"text\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    tokens = _tokens(text, \"word\" if tok == \"word\" else \"whitespace\")\n"

        "    if len(tokens) > MAX_TOKENS:\n"

        "        _fail(\"token cap exceeded\")\n"

        "    for t in tokens:\n"

        "        _str(t, \"token\", 1, MAX_TOKEN)\n"

        "    pos = _opt(r, \"pos\")\n"

        "    if pos is not None:\n"

        "        _list(pos, \"pos\", len(tokens), len(tokens))\n"

        "        for p in pos:\n"

        "            _str(p, \"pos tag\", 1, 32)\n"

        "    lemmas, sources, applied = [], [], []\n"

        "    for i, t in enumerate(tokens):\n"

        "        key = t\n";
    static char program_2[] =
        "        tag = pos[i] if pos is not None else None\n"

        "        if tag is not None and key + \"/\" + tag in lex:\n"

        "            lemmas.append(lex[key + \"/\" + tag])\n"

        "            sources.append(\"pos_lexicon\")\n"

        "            applied.append([])\n"

        "            continue\n"

        "        if key in lex:\n"

        "            lemmas.append(lex[key])\n"

        "            sources.append(\"lexicon\")\n"

        "            applied.append([])\n"

        "            continue\n"

        "        if ci and key.lower() in lex:\n"

        "            lemmas.append(lex[key.lower()])\n"

        "            sources.append(\"lexicon\")\n"

        "            applied.append([])\n"

        "            continue\n"

        "        pick = _best_rule(key, rules)\n"

        "        if pick is not None:\n"

        "            lemmas.append(pick[0])\n"

        "            sources.append(\"rule\")\n"

        "            applied.append([pick[1]])\n"

        "            continue\n"

        "        lemmas.append(key)\n"

        "        sources.append(\"identity\")\n"

        "        applied.append([])\n"

        "    if mode == \"lemmas\":\n"

        "        return lemmas\n"

        "    return {\"lemmas\": lemmas, \"tokens\": tokens, \"sources\": sources,\n"

        "            \"rules_applied\": applied, \"tokenizer\": tok, \"normalize\": norm,\n"

        "            \"lowercase\": low, \"case_insensitive\": ci, \"lexicon_size\": len(lex),\n"

        "            \"rule_count\": len(rules), \"pos\": pos}\n"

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
    char program[8423 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    memcpy(program + off, program_2, sizeof(program_2) - 1); off += sizeof(program_2) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
