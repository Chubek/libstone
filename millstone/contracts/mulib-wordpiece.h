#ifndef MULIB_WORDPIECE_H
#define MULIB_WORDPIECE_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_wordpiece_run: greedy longest-match WordPiece tokenization using a
 * request-supplied vocabulary, returning token ids.
 * Request (JSON object):
 *   model: required, path to JSON or inline object. Recognized shape:
 *     {"model":{"type":"WordPiece","vocab":{token:id,...}|[token,...],
 *     "unk_token":"[UNK]","continuing_subword_prefix":"##",
 *     "max_input_chars_per_word":100}}; the inner object alone is accepted.
 *     list vocab gives ids by index; file cap 1048576 bytes.
 *   text: str, required, <=8192 code points, no unpaired surrogates.
 *   params (object, optional; options may also be top-level):
 *     mode: "ids" (default), "tokens", "detail".
 *     normalize: "none" (default), NFC/NFD/NFKC/NFKD; lowercase: bool (default
 *       false); strip_accents: bool (default false, NFD + drop category Mn).
 *     pre_tokenizer: "word" (default, re.findall(r"\w+|[^\w\s]")),
 *       "whitespace", "characters".
 *     unk_token (default model's or "[UNK]"), continuing_subword_prefix
 *       (default model's or "##"), max_input_chars_per_word 1..256 (default
 *       model's or 100); add_special_tokens: bool (default false) with
 *       cls_token "[CLS]" and sep_token "[SEP]" (both must be in vocab).
 * Response: "ids" -> list[int] (baseline shape); "tokens" -> list[str];
 *   "detail" -> {ids, tokens, words, pieces, unknown_words, vocab_size,
 *   model_type, normalize, lowercase, strip_accents, pre_tokenizer,
 *   continuing_subword_prefix, unk_token, max_input_chars_per_word,
 *   add_special_tokens}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No tokenizers.
 * Algorithm: normalize/lowercase/strip accents, pre-tokenize, then per word take
 *   the longest vocabulary prefix from the current position (prefixing
 *   continuing_subword_prefix after the first piece); if no prefix exists or the
 *   word exceeds max_input_chars_per_word, emit one unk_token for the word.
 *   Complexity O(W*L^2) substring lookups with W <= 2048 words, L <= 256 code
 *   points; caps: 32768 vocab entries, 8192 tokens, 8192 text chars.
 *   Deterministic: no RNG, longest-prefix and list-order ties are stable.
 * Simplifications: NOT HuggingFace tokenizers' WordPiece. Only the vocabulary,
 *   unk_token, continuation prefix and word-length limit of tokenizer.json are
 *   read; no BertNormalizer (Chinese character splitting, control-char cleanup,
 *   accent stripping by default), no pre/post processors or added/special tokens
 *   unless add_special_tokens is requested, no tokenizer trainer and no [UNK]
 *   fallback beyond a single token per word. Normalization and pre-tokenization
 *   are explicit request options with defaults that match the reduced behaviour
 *   described here, not the defaults of a BERT pipeline. Only the baseline
 *   request names and list[int] response shape are preserved; no claim of id
 *   equivalence to any external tokenizer is made.
 */
static inline int mulib_wordpiece_run(int input, int output)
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

        "MAX_WORDS = 2048\n"

        "MAX_VOCAB = 32768\n"

        "MAX_TOKENS = 8192\n"

        "MAX_WORD_CHARS = 256\n"

        "\n"

        "def _wp_model(r):\n"

        "    m = _read_model(r)\n"

        "    if isinstance(m, dict):\n"

        "        inner = m.get(\"model\", m)\n"

        "    else:\n"

        "        inner = None\n"

        "    if not isinstance(inner, dict):\n"

        "        _fail(\"model must be an object\")\n"

        "    typ = inner.get(\"type\", \"WordPiece\")\n"

        "    if not isinstance(typ, str) or typ.lower() != \"wordpiece\":\n"

        "        _fail(\"model type is not WordPiece\")\n"

        "    raw = inner.get(\"vocab\")\n"

        "    if isinstance(raw, dict):\n"

        "        if len(raw) > MAX_VOCAB:\n"

        "            _fail(\"vocab exceeds cap\")\n"

        "        vocab = {}\n"

        "        for k, v in raw.items():\n"

        "            _str(k, \"vocab key\", 1, 128)\n"

        "            if isinstance(v, bool) or not isinstance(v, int) or not 0 <= v <= 2147483647:\n"

        "                _fail(\"vocab ids must be nonnegative integers\")\n"

        "            vocab[k] = v\n"

        "    elif isinstance(raw, list):\n"

        "        _list(raw, \"vocab\", 1, MAX_VOCAB)\n"

        "        vocab = {}\n"

        "        for i, k in enumerate(raw):\n"

        "            _str(k, \"vocab key\", 1, 128)\n"

        "            if k in vocab:\n"

        "                _fail(\"duplicate vocab entry\")\n"

        "            vocab[k] = i\n"

        "    else:\n"

        "        _fail(\"model.vocab must be an object or list\")\n"

        "    return vocab, inner\n"

        "\n"

        "def _wp_word(word, vocab, cont, max_chars, unk):\n"

        "    if len(word) > max_chars:\n"

        "        return [unk], True\n"

        "    pieces, start = [], 0\n"

        "    while start < len(word):\n"

        "        end, cur = len(word), None\n"

        "        while start < end:\n"

        "            sub = word[start:end]\n"

        "            key = cont + sub if start > 0 else sub\n"

        "            if key in vocab:\n"

        "                cur = key\n"

        "                break\n"

        "            end -= 1\n"

        "        if cur is None:\n"

        "            return [unk], True\n"

        "        pieces.append(cur)\n"

        "        start = end\n"

        "    return pieces, False\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"ids\"), \"mode\", (\"ids\", \"tokens\", \"detail\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"none\"))\n"

        "    low = _bool(_opt(r, \"lowercase\", False), \"lowercase\")\n"

        "    strip = _bool(_opt(r, \"strip_accents\", False), \"strip_accents\")\n"

        "    tok = _enum(_opt(r, \"pre_tokenizer\", \"word\"), \"pre_tokenizer\",\n"

        "                (\"word\", \"whitespace\", \"characters\"))\n"

        "    add_special = _bool(_opt(r, \"add_special_tokens\", False), \"add_special_tokens\")\n"

        "    vocab, inner = _wp_model(r)\n"

        "    cont = _opt(r, \"continuing_subword_prefix\", inner.get(\"continuing_subword_prefix\", \"##\"))\n"

        "    _str(cont, \"continuing_subword_prefix\", 0, 16)\n"

        "    unk = _opt(r, \"unk_token\", inner.get(\"unk_token\", \"[UNK]\"))\n"

        "    _str(unk, \"unk_token\", 1, 128)\n"

        "    if unk not in vocab:\n"

        "        _fail(\"unk_token is not in vocab\")\n"

        "    max_chars = _int(_opt(r, \"max_input_chars_per_word\", inner.get(\"max_input_chars_per_word\", 100)),\n"

        "                     \"max_input_chars_per_word\", 1, MAX_WORD_CHARS)\n"

        "    cls = _opt(r, \"cls_token\", \"[CLS]\")\n"

        "    sep = _opt(r, \"sep_token\", \"[SEP]\")\n"

        "    if add_special:\n"

        "        _str(cls, \"cls_token\", 1, 128)\n"

        "        _str(sep, \"sep_token\", 1, 128)\n";
    static char program_2[] =
        "        if cls not in vocab or sep not in vocab:\n"

        "            _fail(\"special token is not in vocab\")\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_TEXT), \"text\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if strip:\n"

        "        text = \"\".join(c for c in unicodedata.normalize(\"NFD\", text)\n"

        "                       if unicodedata.category(c) != \"Mn\")\n"

        "        text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    words = _tokens(text, tok)\n"

        "    if len(words) > MAX_WORDS:\n"

        "        _fail(\"text exceeds word cap\")\n"

        "    pieces, unknown = [], []\n"

        "    for w in words:\n"

        "        p, bad = _wp_word(w, vocab, cont, max_chars, unk)\n"

        "        pieces.append(p)\n"

        "        if bad:\n"

        "            unknown.append(w)\n"

        "    flat = [p for ps in pieces for p in ps]\n"

        "    if len(flat) > MAX_TOKENS:\n"

        "        _fail(\"token cap exceeded\")\n"

        "    ids = [vocab[p] for p in flat]\n"

        "    if add_special:\n"

        "        ids = [vocab[cls]] + ids + [vocab[sep]]\n"

        "        flat = [cls] + flat + [sep]\n"

        "    if mode == \"ids\":\n"

        "        return ids\n"

        "    if mode == \"tokens\":\n"

        "        return flat\n"

        "    return {\"ids\": ids, \"tokens\": flat, \"words\": words, \"pieces\": pieces,\n"

        "            \"unknown_words\": unknown, \"vocab_size\": len(vocab),\n"

        "            \"model_type\": \"WordPiece\", \"normalize\": norm, \"lowercase\": low,\n"

        "            \"strip_accents\": strip, \"pre_tokenizer\": tok,\n"

        "            \"continuing_subword_prefix\": cont, \"unk_token\": unk,\n"

        "            \"max_input_chars_per_word\": max_chars,\n"

        "            \"add_special_tokens\": add_special}\n"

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
    char program[8732 + 1];
    size_t off = 0;
    memcpy(program + off, program_0, sizeof(program_0) - 1); off += sizeof(program_0) - 1;
    memcpy(program + off, program_1, sizeof(program_1) - 1); off += sizeof(program_1) - 1;
    memcpy(program + off, program_2, sizeof(program_2) - 1); off += sizeof(program_2) - 1;
    program[off] = 0;
    char *args[] = {(char *)"python3", (char *)"-c", program, NULL};
    return mulib_nlp_process(args, input, output);
}
#endif
