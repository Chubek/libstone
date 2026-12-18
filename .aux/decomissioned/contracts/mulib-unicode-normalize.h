#ifndef MULIB_UNICODE_NORMALIZE_H
#define MULIB_UNICODE_NORMALIZE_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_unicode_normalize_run: apply Unicode normalization forms with optional
 * accent stripping and case folding, for one text or a batch.
 * Request (JSON object):
 *   text: str, required except in "batch" mode, <=65536 code points, no
 *     unpaired surrogates.
 *   form: str, required, one of NFC/NFD/NFKC/NFKD (case-insensitive).
 *   texts: list[str], required for "batch" mode, 1..256 items, each <=65536
 *     code points.
 *   params (object, optional; options may also be top-level):
 *     mode: "text" (default), "batch", "detail", "check".
 *     strip_accents: bool (default false; decompose to NFD, drop category Mn
 *       combining marks, then re-apply form); casefold: bool (default false,
 *       str.casefold after normalization).
 * Response: "text" -> one normalized string (baseline shape); "batch" ->
 *   list[str]; "check" -> bool (unicodedata.is_normalized(form,text), ignoring
 *   the two optional transforms); "detail" -> {text, form, strip_accents,
 *   casefold, changed, is_normalized, is_normalized_result, nfc, nfd, nfkc,
 *   nfkd, char_length, byte_length}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No third-party
 *   normalizer; unicodedata uses the Python build's Unicode database.
 * Algorithm: unicodedata.normalize(form, text); optional NFD-plus-mark-removal
 *   and str.casefold. "check" uses unicodedata.is_normalized on the input.
 *   Complexity O(len(text)) time and memory per form (O(4*n) for "detail");
 *   caps: 65536 code points per text (input and result), 256 batch texts.
 *   Deterministic: no RNG, no locale.
 * Simplifications: no ICU Normalizer2, no custom normalization profiles, no
 *   FCD/FCC, no per-locale case folding, no compatibility-fold removal of
 *   spacing marks beyond category Mn, and no UTF-8 byte-offset reporting.
 *   The Unicode version is that of the running Python 3 interpreter. Only the
 *   baseline request names and string response shape are preserved; for the
 *   baseline request (no options) this is exactly unicodedata.normalize.
 */
static inline int mulib_unicode_normalize_run(int input, int output)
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

        "MAX_TEXTS = 256\n"

        "FORMS = (\"NFC\", \"NFD\", \"NFKC\", \"NFKD\", \"nfc\", \"nfd\", \"nfkc\", \"nfkd\")\n"

        "\n"

        "def _one(s, form, strip, fold):\n"

        "    t = unicodedata.normalize(form, s) if form != \"none\" else s\n"

        "    if strip:\n"

        "        t = \"\".join(c for c in unicodedata.normalize(\"NFD\", t)\n"

        "                    if unicodedata.category(c) != \"Mn\")\n"

        "        if form != \"none\":\n"

        "            t = unicodedata.normalize(form, t)\n"

        "    if fold:\n"

        "        t = t.casefold()\n"

        "    return t\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"text\"), \"mode\", (\"text\", \"batch\", \"detail\", \"check\"))\n"

        "    form = _enum(r.get(\"form\"), \"form\", FORMS).upper()\n"

        "    strip = _bool(_opt(r, \"strip_accents\", False), \"strip_accents\")\n"

        "    fold = _bool(_opt(r, \"casefold\", False), \"casefold\")\n"

        "    if mode == \"batch\":\n"

        "        texts = _opt(r, \"texts\")\n"

        "        _list(texts, \"texts\", 1, MAX_TEXTS)\n"

        "        out = []\n"

        "        for s in texts:\n"

        "            t = _one(_check_text(_str(s, \"text\", 0, MAX_CHARS), \"text\"), form, strip, fold)\n"

        "            _check_text(t, \"normalized text\", MAX_CHARS)\n"

        "            out.append(t)\n"

        "        return out\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_CHARS), \"text\")\n"

        "    if mode == \"check\":\n"

        "        return unicodedata.is_normalized(form, text)\n"

        "    out = _one(text, form, strip, fold)\n"

        "    _check_text(out, \"normalized text\", MAX_CHARS)\n"

        "    if mode == \"text\":\n"

        "        return out\n"

        "    return {\"text\": out, \"form\": form, \"strip_accents\": strip, \"casefold\": fold,\n"

        "            \"changed\": out != text, \"is_normalized\": unicodedata.is_normalized(form, text),\n"

        "            \"is_normalized_result\": unicodedata.is_normalized(form, out),\n"

        "            \"nfc\": unicodedata.normalize(\"NFC\", out),\n"

        "            \"nfd\": unicodedata.normalize(\"NFD\", out),\n"

        "            \"nfkc\": unicodedata.normalize(\"NFKC\", out),\n"

        "            \"nfkd\": unicodedata.normalize(\"NFKD\", out),\n"

        "            \"char_length\": len(out), \"byte_length\": len(out.encode(\"utf-8\"))}\n"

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
    char program[6245 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
