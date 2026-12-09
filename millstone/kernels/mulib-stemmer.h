#ifndef MULIB_STEMMER_H
#define MULIB_STEMMER_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_stemmer_run: deterministic rule-driven stemming of a token list, using
 * a Porter-style cascade for English or request-supplied suffix rules.
 * Request (JSON object):
 *   language: str, required, 2..32 chars, lower-cased for dispatch. "english"
 *     /"en" defaults to the built-in "porter" algorithm; any other language
 *     requires request-supplied rules.
 *   tokens: list[str], required, 0..4096 items, <=128 code points each.
 *   params (object, optional; options may also be top-level):
 *     mode: "stems" (default), "detail".
 *     algorithm: "porter" (default for english/en) or "suffix".
 *     rules: required for "suffix", a list of {"suffix","replacement",
 *       "min_stem"} objects or [suffix,replacement,min_stem] lists, or an
 *       object mapping language -> such a list; <=256 rules per language.
 *     max_steps: int 1..16 (default 4) iterative longest-suffix cascade steps.
 *     normalize: "none" (default), NFC/NFD/NFKC/NFKD; lowercase: bool (default
 *       true, applied before stemming).
 * Response: "stems" -> list[str] (baseline shape); "detail" -> {stems, tokens,
 *   language, algorithm, lowercase, normalize, rule_count, max_steps, steps}
 *   where steps lists the suffixes applied per token.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No nltk.
 * Algorithm: "porter" implements Porter's 1980 steps 1a-5b (consonant/vowel
 *   measure, *v*, *d, *o conditions) with longest-suffix selection within each
 *   step. "suffix" repeatedly applies the longest matching request rule whose
 *   remaining stem length >= min_stem, up to max_steps; ties are lexical.
 *   Complexity O(total_token_chars * steps * rules) for "suffix" and
 *   O(total_token_chars * constant) for "porter"; caps: 4096 tokens,
 *   128 chars/token, 256 rules, 16 steps. Deterministic: no RNG, stable ties,
 *   no global state; no seed needed.
 * Simplifications: NOT NLTK SnowballStemmer. Snowball's language-specific
 *   stemmers (and its English stemmer with R1/R2 regions and stopword
 *   exception lists) are not implemented; "porter" is a compact reading of the
 *   1980 cascade and does not reproduce every published Porter example
 *   (e.g. "gyroscopic" -> "gyroscop", not "gyrop"); no exception dictionaries,
 *   no stemming of non-English languages without supplied rules, no POS or
 *   dictionary lookup. Only the baseline request names and list[str] response
 *   shape are preserved; no claim of equivalence to Snowball is made.
 */
static inline int mulib_stemmer_run(int input, int output)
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

        "MAX_TOKENS = 4096\n"

        "MAX_TOKEN = 128\n"

        "MAX_RULES = 256\n"

        "MAX_STEPS = 16\n"

        "VOWELS = \"aeiou\"\n"

        "\n"

        "def _cons(w, i):\n"

        "    c = w[i]\n"

        "    if c in VOWELS:\n"

        "        return False\n"

        "    if c == \"y\":\n"

        "        return True if i == 0 else not _cons(w, i - 1)\n"

        "    return True\n"

        "\n"

        "def _measure(w):\n"

        "    n, i, m = len(w), 0, 0\n"

        "    while i < n and _cons(w, i):\n"

        "        i += 1\n"

        "    while i < n:\n"

        "        while i < n and not _cons(w, i):\n"

        "            i += 1\n"

        "        if i >= n:\n"

        "            break\n"

        "        m += 1\n"

        "        while i < n and _cons(w, i):\n"

        "            i += 1\n"

        "    return m\n"

        "\n"

        "def _has_vowel(w):\n"

        "    return any(not _cons(w, i) for i in range(len(w)))\n"

        "\n"

        "def _dbl(w):\n"

        "    return len(w) > 1 and w[-1] == w[-2] and _cons(w, len(w) - 1)\n"

        "\n"

        "def _cvc(w):\n"

        "    n = len(w)\n"

        "    if n < 3:\n"

        "        return False\n"

        "    return (_cons(w, n - 3) and not _cons(w, n - 2) and _cons(w, n - 1)\n"

        "            and w[-1] not in \"wxy\")\n"

        "\n"

        "def _suf(w, suf, rep, cond=None):\n"

        "    if suf and w.endswith(suf):\n"

        "        stem = w[:-len(suf)]\n"

        "        if cond is None or cond(stem):\n"

        "            return stem + rep\n"

        "    return None\n"

        "\n"

        "def _longest(w, pairs, cond=None):\n"

        "    picks = [(len(suf), -i, suf, rep) for i, (suf, rep) in enumerate(pairs)\n"

        "             if suf and w.endswith(suf) and (cond is None or cond(w[:-len(suf)]))]\n"

        "    if not picks:\n"

        "        return w\n"

        "    _, _, suf, rep = max(picks)\n"

        "    return w[:-len(suf)] + rep\n"

        "\n"

        "def _porter(w):\n"

        "    if len(w) <= 2:\n"

        "        return w\n"

        "    # step 1a\n"

        "    if w.endswith(\"sses\"):\n"

        "        w = w[:-2]\n"

        "    elif w.endswith(\"ies\"):\n"

        "        w = w[:-2]\n"

        "    elif w.endswith(\"ss\"):\n"

        "        pass\n"

        "    elif w.endswith(\"s\"):\n"

        "        w = w[:-1]\n"

        "    # step 1b\n"

        "    if w.endswith(\"eed\"):\n"

        "        if _measure(w[:-3]) > 0:\n"

        "            w = w[:-3] + \"ee\"\n"

        "    else:\n"

        "        out = _suf(w, \"ed\", \"\", _has_vowel)\n"

        "        if out is None:\n"

        "            out = _suf(w, \"ing\", \"\", _has_vowel)\n"

        "        if out is not None:\n"

        "            w = out\n"

        "            if w.endswith(\"at\"):\n"

        "                w = w[:-2] + \"ate\"\n"

        "            elif w.endswith(\"bl\"):\n"

        "                w = w[:-2] + \"ble\"\n"

        "            elif w.endswith(\"iz\"):\n"

        "                w = w[:-2] + \"ize\"\n"

        "            elif _dbl(w) and w[-1] not in \"lsz\":\n"

        "                w = w[:-1]\n"

        "            elif _measure(w) == 1 and _cvc(w):\n"

        "                w += \"e\"\n"

        "    # step 1c\n"

        "    out = _suf(w, \"y\", \"i\", _has_vowel)\n"

        "    if out is not None:\n"

        "        w = out\n"

        "    # step 2\n"

        "    w = _longest(w, [(\"ational\", \"ate\"), (\"tional\", \"tion\"), (\"enci\", \"ence\"),\n"

        "                     (\"anci\", \"ance\"), (\"abli\", \"able\"), (\"entli\", \"ent\"),\n"

        "                     (\"izer\", \"ize\"), (\"ization\", \"ize\"), (\"ation\", \"ate\"),\n"

        "                     (\"ator\", \"ate\"), (\"alism\", \"al\"), (\"iveness\", \"ive\"),\n"

        "                     (\"fulness\", \"ful\"), (\"ousness\", \"ous\"), (\"ousli\", \"ous\"),\n"

        "                     (\"aliti\", \"al\"), (\"iviti\", \"ive\"), (\"biliti\", \"ble\"),\n"

        "                     (\"iciti\", \"ic\"), (\"alli\", \"al\"), (\"eli\", \"e\"),\n"

        "                     (\"logi\", \"log\")],\n";
    static char program_2[] =
        "                 lambda s: _measure(s) > 0)\n"

        "    # step 3\n"

        "    w = _longest(w, [(\"icate\", \"ic\"), (\"ative\", \"\"), (\"alize\", \"al\"),\n"

        "                     (\"iciti\", \"ic\"), (\"ical\", \"ic\"), (\"ful\", \"\"), (\"ness\", \"\")],\n"

        "                 lambda s: _measure(s) > 0)\n"

        "    # step 4 (ION is treated separately)\n"

        "    step4 = [(\"ement\", \"\"), (\"ance\", \"\"), (\"ence\", \"\"), (\"able\", \"\"),\n"

        "             (\"ible\", \"\"), (\"ment\", \"\"), (\"ant\", \"\"), (\"ent\", \"\"),\n"

        "             (\"al\", \"\"), (\"er\", \"\"), (\"ic\", \"\"), (\"ou\", \"\"),\n"

        "             (\"ism\", \"\"), (\"ate\", \"\"), (\"iti\", \"\"), (\"ous\", \"\"),\n"

        "             (\"ive\", \"\"), (\"ize\", \"\")]\n"

        "    w = _longest(w, step4, lambda s: _measure(s) > 1)\n"

        "    out = _suf(w, \"ion\", \"\", lambda s: _measure(s) > 1 and s[-1:] in (\"s\", \"t\"))\n"

        "    if out is not None:\n"

        "        w = out\n"

        "    # step 5a\n"

        "    if w.endswith(\"e\"):\n"

        "        stem = w[:-1]\n"

        "        if _measure(stem) > 1 or (_measure(stem) == 1 and not _cvc(stem)):\n"

        "            w = stem\n"

        "    # step 5b\n"

        "    if _measure(w) > 1 and _dbl(w) and w.endswith(\"l\"):\n"

        "        w = w[:-1]\n"

        "    return w\n"

        "\n"

        "def _rules_for(r, lang):\n"

        "    raw = _opt(r, \"rules\")\n"

        "    if raw is None:\n"

        "        _fail(\"rules are required for suffix algorithm\")\n"

        "    if isinstance(raw, dict):\n"

        "        if lang not in raw:\n"

        "            _fail(\"no rules for language\")\n"

        "        raw = raw[lang]\n"

        "    _list(raw, \"rules\", 1, MAX_RULES)\n"

        "    rules = []\n"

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

        "        rules.append((suf, rep, mn))\n"

        "    return rules\n"

        "\n"

        "def _suffix_stem(w, rules, max_steps):\n"

        "    applied = []\n"

        "    for _ in range(max_steps):\n"

        "        picks = [(len(suf), suf, rep, mn) for suf, rep, mn in rules\n"

        "                 if w.endswith(suf) and len(w) - len(suf) >= mn]\n"

        "        if not picks:\n"

        "            break\n"

        "        _, suf, rep, mn = max(picks, key=lambda x: (x[0], x[1], x[2]))\n"

        "        w = w[:-len(suf)] + rep\n"

        "        applied.append(suf)\n"

        "        if len(w) > MAX_TOKEN:\n"

        "            _fail(\"stem exceeds cap\")\n"

        "    return w, applied\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"stems\"), \"mode\", (\"stems\", \"detail\"))\n"

        "    lang = _str(r.get(\"language\"), \"language\", 2, 32).lower()\n"

        "    default_alg = \"porter\" if lang in (\"english\", \"en\") else \"suffix\"\n"

        "    alg = _enum(_opt(r, \"algorithm\", default_alg), \"algorithm\", (\"porter\", \"suffix\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"none\"))\n"

        "    low = _bool(_opt(r, \"lowercase\", True), \"lowercase\")\n"

        "    max_steps = _int(_opt(r, \"max_steps\", 4), \"max_steps\", 1, MAX_STEPS)\n"

        "    rules = _rules_for(r, lang) if alg == \"suffix\" else []\n"

        "    tokens = _list(r.get(\"tokens\"), \"tokens\", 0, MAX_TOKENS)\n"

        "    out, steps = [], []\n"

        "    for t in tokens:\n"

        "        t = _check_text(_str(t, \"token\", 0, MAX_TOKEN), \"token\")\n"

        "        w = _apply_norm(t, norm)\n"

        "        if low:\n"

        "            w = w.lower()\n"

        "        if alg == \"porter\":\n"

        "            out.append(_porter(w))\n"

        "            steps.append([])\n"

        "        else:\n";
    static char program_3[] =
        "            stem, applied = _suffix_stem(w, rules, max_steps)\n"

        "            out.append(stem)\n"

        "            steps.append(applied)\n"

        "    if mode == \"stems\":\n"

        "        return out\n"

        "    return {\"stems\": out, \"tokens\": tokens, \"language\": lang,\n"

        "            \"algorithm\": alg, \"lowercase\": low, \"normalize\": norm,\n"

        "            \"rule_count\": len(rules), \"max_steps\": max_steps, \"steps\": steps}\n"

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
    char program[10990 + 1];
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
