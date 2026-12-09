#ifndef MULIB_SENTENCEBREAK_H
#define MULIB_SENTENCEBREAK_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_sentencebreak_run: deterministic Unicode-aware rule-based sentence
 * boundary detection with request-supplied abbreviations.
 * Request (JSON object):
 *   text: str, required, <=65536 code points, no unpaired surrogates.
 *   language: str, required, 2..32 chars (e.g. "english"); only "english"/"en"
 *     selects a documented built-in abbreviation list ({mr, mrs, ms, dr, prof,
 *     inc, ltd, vs, etc, e.g, i.e, u.s, fig, no, st, jr, sr}); other languages
 *     get an empty list and must supply abbreviations.
 *   params (object, optional; options may also be top-level):
 *     mode: "sentences" (default), "spans", "detail".
 *     abbreviations: list[str] (default [], <=512) added to the built-in list,
 *       lower-cased and stripped of trailing "." before matching.
 *     suppress_initials: bool (default true; suppresses "A." style breaks),
 *       newline_breaks: bool (default false; also break on blank lines),
 *       keep_whitespace: bool (default false; attach trailing whitespace).
 * Response: "sentences" -> list[str] of trimmed sentences (baseline shape);
 *   "spans" -> list of [start,end] code-point offsets into the original text;
 *   "detail" -> {sentences, spans, language, abbreviations, breaks,
 *   suppress_initials, newline_breaks, keep_whitespace, text_length}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No nltk/punkt data.
 * Algorithm: scan code points; a terminal in ".!?。！？।" closes a sentence when
 *   it is followed by optional closing characters in ")]}\"'»’" and then
 *   whitespace or end of text. Suppressed when the preceding word is a known
 *   abbreviation, when a "." sits between digits, or when it is a single capital
 *   initial (suppress_initials). Leading/trailing whitespace is trimmed.
 *   Complexity O(len(text)) with bounded look-back to the previous whitespace;
 *   caps: 65536 chars, 512 abbreviations, 4096 sentences. Deterministic: no RNG,
 *   no locale state, sorted abbreviation diagnostics.
 * Simplifications: NOT PunktSentenceTokenizer. No trained punkt parameters,
 *   abbreviation types, collocations, orthographic heuristics, paragraph start
 *   detection, or language data files; "language" only selects the built-in
 *   English abbreviation list above. Quotes do not nest, decimal detection is
 *   local (digit "." digit), and spans are code-point offsets, not byte offsets.
 *   Only the baseline request names and list[str] response shape are preserved;
 *   no claim of boundary equivalence to nltk.sent_tokenize is made.
 */
static inline int mulib_sentencebreak_run(int input, int output)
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

        "MAX_ABBREV = 512\n"

        "MAX_SENTENCES = 4096\n"

        "TERMINALS = set(\".!\?\\u3002\\uff01\\uff1f\\u0964\")\n"

        "CLOSERS = set(\")]}\\\"'\\u00bb\\u2019\")\n"

        "ENGLISH_ABBREV = set((\"mr\", \"mrs\", \"ms\", \"dr\", \"prof\", \"inc\", \"ltd\", \"vs\",\n"

        "                      \"etc\", \"e.g\", \"i.e\", \"u.s\", \"fig\", \"no\", \"st\", \"jr\", \"sr\"))\n"

        "\n"

        "def _exception(text, k, abbrs, initials):\n"

        "    ch = text[k]\n"

        "    if ch == \".\" and k > 0 and k + 1 < len(text) and text[k - 1].isdigit() and text[k + 1].isdigit():\n"

        "        return True\n"

        "    start = k\n"

        "    while start > 0 and not text[start - 1].isspace():\n"

        "        start -= 1\n"

        "    word = text[start:k + 1].lower().rstrip(\".\")\n"

        "    if word in abbrs:\n"

        "        return True\n"

        "    if initials and ch == \".\" and k - start == 1 and text[k - 1].isupper():\n"

        "        return True\n"

        "    return False\n"

        "\n"

        "def _spans(text, abbrs, initials, newline_breaks):\n"

        "    n, start, out, reasons = len(text), 0, [], []\n"

        "    while start < n:\n"

        "        s = start\n"

        "        while s < n and text[s].isspace():\n"

        "            s += 1\n"

        "        if s >= n:\n"

        "            break\n"

        "        end, reason, k = None, \"eof\", s\n"

        "        while k < n:\n"

        "            if text[k] in TERMINALS:\n"

        "                j = k + 1\n"

        "                while j < n and text[j] in CLOSERS:\n"

        "                    j += 1\n"

        "                if (j >= n or text[j].isspace()) and not _exception(text, k, abbrs, initials):\n"

        "                    end, reason = j, text[k]\n"

        "                    break\n"

        "            if newline_breaks and text[k] == \"\\n\" and k + 1 < n and text[k + 1] == \"\\n\":\n"

        "                end, reason = k, \"blank_line\"\n"

        "                break\n"

        "            k += 1\n"

        "        if end is None:\n"

        "            end = n\n"

        "        e = end\n"

        "        while e > s and text[e - 1].isspace():\n"

        "            e -= 1\n"

        "        out.append((s, e))\n"

        "        reasons.append(reason)\n"

        "        if len(out) > MAX_SENTENCES:\n"

        "            _fail(\"sentence cap exceeded\")\n"

        "        start = end if end > start else start + 1\n"

        "    return out, reasons\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"sentences\"), \"mode\", (\"sentences\", \"spans\", \"detail\"))\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_CHARS), \"text\")\n"

        "    lang = _str(r.get(\"language\"), \"language\", 2, 32).lower()\n"

        "    abbrs = set(ENGLISH_ABBREV) if lang in (\"english\", \"en\") else set()\n"

        "    extra = _opt(r, \"abbreviations\", [])\n"

        "    _list(extra, \"abbreviations\", 0, MAX_ABBREV)\n"

        "    for a in extra:\n"

        "        abbrs.add(_str(a, \"abbreviation\", 1, 32).lower().rstrip(\".\"))\n"

        "    initials = _bool(_opt(r, \"suppress_initials\", True), \"suppress_initials\")\n"

        "    newlines = _bool(_opt(r, \"newline_breaks\", False), \"newline_breaks\")\n"

        "    keep_ws = _bool(_opt(r, \"keep_whitespace\", False), \"keep_whitespace\")\n"

        "    spans, reasons = _spans(text, abbrs, initials, newlines)\n"

        "    if mode == \"spans\":\n"

        "        return [[s, e] for s, e in spans]\n"

        "    sentences = []\n"

        "    for s, e in spans:\n"

        "        if keep_ws:\n"

        "            while e < len(text) and text[e].isspace():\n"

        "                e += 1\n"

        "        sentences.append(text[s:e])\n";
    static char program_2[] =
        "    if mode == \"sentences\":\n"

        "        return sentences\n"

        "    return {\"sentences\": sentences, \"spans\": [[s, e] for s, e in spans],\n"

        "            \"language\": lang, \"abbreviations\": sorted(abbrs), \"breaks\": reasons,\n"

        "            \"suppress_initials\": initials, \"newline_breaks\": newlines,\n"

        "            \"keep_whitespace\": keep_ws, \"text_length\": len(text)}\n"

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
    char program[7596 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    memcpy(program + off, program_2, sizeof(program_2) - 1); off += sizeof(program_2) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
