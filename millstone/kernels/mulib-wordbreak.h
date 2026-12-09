#ifndef MULIB_WORDBREAK_H
#define MULIB_WORDBREAK_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_wordbreak_run: Unicode word and grapheme boundary extraction with a
 * configurable regex pattern and normalization.
 * Request (JSON object):
 *   text: str, required, <=65536 code points, no unpaired surrogates.
 *   params (object, optional; options may also be top-level):
 *     mode: "words" (default), "spans", "graphemes", "detail".
 *     pattern: str 1..256 (default r"(?V1)\b\w+(?:\u200c\w+)*\b", the baseline
 *       pattern), compiled as regex VERSION1 with regex.WORD when
 *       word_boundary is true; "graphemes" always uses r"\X" on the same text.
 *     word_boundary: bool (default true; adds regex.WORD); normalize: "none"
 *       (default), NFC/NFD/NFKC/NFKD; lowercase: bool (default false);
 *       unique: bool (default false, keep first occurrences); limit: int 1..4096
 *       (default 4096, also the match cap).
 * Response: "words" -> list[str] of matches (baseline shape); "spans" -> list of
 *   [start,end] code-point offsets; "graphemes" -> list[str] of extended
 *   grapheme clusters; "detail" -> {words, spans, graphemes, grapheme_count,
 *   count, pattern, normalize, lowercase, unique, word_boundary, text_length}.
 * Errors: invalid request, bad pattern, match timeout or cap violation ->
 *   exactly {"error":"<short msg>"} on stdout and sys.exit(2); unexpected
 *   internal errors use the same stable form. Success -> 0 and strict JSON
 *   (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib
 *   (json, io, sys, math, re, os, unicodedata, collections) and the available
 *   `regex` module for UAX#29-style word/grapheme boundaries.
 * Algorithm: optional unicodedata normalization and case folding, then a
 *   VERSION1 regex finditer over the text with a 2-second match timeout;
 *   grapheme mode uses regex's \X (extended grapheme clusters). Offsets are
 *   code-point offsets produced by the regex engine. Complexity O(n) typical,
 *   pattern-dependent worst case bounded by the timeout; caps: 65536 chars,
 *   256 pattern chars, 4096 returned items, 2s per scan. Deterministic: no RNG,
 *   match order is text order, dedupe keeps first occurrences.
 * Simplifications: no ICU BreakIterator, no locale tailoring beyond regex.WORD,
 *   no dictionary or sentence segmentation, no byte offsets, and no protection
 *   against a user-supplied pattern that allocates heavily (only a time cap).
 *   Only the baseline request name and list[str] response shape are preserved.
 */
static inline int mulib_wordbreak_run(int input, int output)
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

        "MAX_PATTERN = 256\n"

        "MAX_ITEMS = 4096\n"

        "DEFAULT_PATTERN = r\"(\?V1)\\b\\w+(\?:\\u200c\\w+)*\\b\"\n"

        "\n"

        "def _compile(pattern, word_boundary):\n"

        "    import regex\n"

        "    flags = regex.V1 | (regex.WORD if word_boundary else 0)\n"

        "    try:\n"

        "        return regex.compile(pattern, flags)\n"

        "    except Exception:\n"

        "        _fail(\"invalid pattern\")\n"

        "\n"

        "def _matches(pat, text):\n"

        "    try:\n"

        "        out = [(m.group(), m.start(), m.end()) for m in pat.finditer(text, timeout=2)]\n"

        "    except Exception:\n"

        "        _fail(\"pattern match timed out or exceeded cap\")\n"

        "    if len(out) > MAX_ITEMS:\n"

        "        _fail(\"match cap exceeded\")\n"

        "    return out\n"

        "\n"

        "def _dedupe(items):\n"

        "    seen, kept = set(), []\n"

        "    for it in items:\n"

        "        if it[0] not in seen:\n"

        "            seen.add(it[0])\n"

        "            kept.append(it)\n"

        "    return kept\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"words\"), \"mode\", (\"words\", \"spans\", \"graphemes\", \"detail\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"none\"))\n"

        "    low = _bool(_opt(r, \"lowercase\", False), \"lowercase\")\n"

        "    uniq = _bool(_opt(r, \"unique\", False), \"unique\")\n"

        "    limit = _int(_opt(r, \"limit\", MAX_ITEMS), \"limit\", 1, MAX_ITEMS)\n"

        "    wb = _bool(_opt(r, \"word_boundary\", True), \"word_boundary\")\n"

        "    pattern = _str(_opt(r, \"pattern\", DEFAULT_PATTERN), \"pattern\", 1, MAX_PATTERN)\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_CHARS), \"text\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    pat = _compile(pattern, wb)\n"

        "    words = _matches(pat, text)\n"

        "    grams = _matches(_compile(r\"\\X\", False), text) if mode in (\"graphemes\", \"detail\") else []\n"

        "    if uniq:\n"

        "        words = _dedupe(words)\n"

        "        grams = _dedupe(grams)\n"

        "    words, grams = words[:limit], grams[:limit]\n"

        "    if mode == \"words\":\n"

        "        return [x[0] for x in words]\n"

        "    if mode == \"spans\":\n"

        "        return [[x[1], x[2]] for x in words]\n"

        "    if mode == \"graphemes\":\n"

        "        return [x[0] for x in grams]\n"

        "    return {\"words\": [x[0] for x in words], \"spans\": [[x[1], x[2]] for x in words],\n"

        "            \"graphemes\": [x[0] for x in grams], \"grapheme_count\": len(grams),\n"

        "            \"count\": len(words), \"pattern\": pattern, \"normalize\": norm,\n"

        "            \"lowercase\": low, \"unique\": uniq, \"word_boundary\": wb,\n"

        "            \"text_length\": len(text)}\n"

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
    char program[6569 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
