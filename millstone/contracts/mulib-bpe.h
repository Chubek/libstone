#ifndef MULIB_BPE_H
#define MULIB_BPE_H
#include "mulib-nlp-process.h"
#include <errno.h>
#include <string.h>

/*
 * mulib_bpe_run: apply (or learn) a deterministic byte-pair encoding from a
 * request-supplied merge table, returning token ids.
 * Request (JSON object):
 *   model: required, path to a tokenizer JSON file or an inline object. Recognized
 *     shape: {"model": {"type":"BPE", "vocab":{token:id,...},
 *     "merges":["A B",...], "unk_token":"<unk>"}}; the inner object alone is
 *     also accepted. Merge rank is list order; file cap 1048576 bytes.
 *   text: str, required for ids/tokens/detail modes, <=8192 code points, no
 *     unpaired surrogates.
 *   corpus: str or list[str], required only for mode "train" (<=256 lines,
 *     <=131072 chars total).
 *   params (object, optional; every option may also be a top-level field):
 *     mode: "ids" (default), "tokens", "train", "detail".
 *     normalize: "none" (default), NFC/NFD/NFKC/NFKD (case-insensitive).
 *     lowercase: bool (default false); pre_tokenizer: "word" (default,
 *       re.findall(r"\w+|[^\w\s]")), "whitespace", "characters".
 *     unk_token: str (default model's unk_token or "<unk>"), must be in vocab.
 *     max_merges: int 1..512 (default 512); vocab_size: int 1..8192, optional
 *       target size for training; corpus/token caps are fixed.
 * Response: "ids" -> list[int] (baseline shape); "tokens" -> list[str] of pieces;
 *   "train" -> {vocab, merges, vocab_size, iterations, words, pre_tokenizer,
 *   normalize, lowercase}; "detail" -> {ids, tokens, pieces, words,
 *   merges_applied, merge_count, vocab_size, model_type, normalize,
 *   pre_tokenizer, lowercase, unk_token}.
 * Errors: invalid request or cap violation -> exactly {"error":"<short msg>"} on
 *   stdout and sys.exit(2); unexpected internal errors use the same stable form.
 *   Success -> 0 and strict JSON (allow_nan=False).
 * Backend/deps: mulib_nlp_process POSIX python3 -c batch; Python stdlib only
 *   (json, io, sys, math, re, os, unicodedata, collections). No tokenizers.
 * Algorithm: normalize/lowercase, pre-tokenize, split each word into code points,
 *   then repeatedly merge the adjacent pair with the lowest merge rank (leftmost
 *   occurrence on ties) until no listed pair remains; map pieces to ids, using
 *   unk_token for unseen pieces. Training counts adjacent pairs across all corpus
 *   words, picks max count with lexicographic pair tie-break, records the merge and
 *   applies it everywhere; base symbols are sorted by code point and new tokens get
 *   successive ids. Complexity O(W*L^2 + M) application and
 *   O(iterations*corpus_symbols*L) training, W words, L word length (<=8192),
 *   M merges (<=512). Caps: text 8192 chars, 2048 words, 8192 vocab entries,
 *   512 merges, 256 corpus lines. Deterministic: ordered merge ranks, stable ties,
 *   no RNG (no seed needed).
 * Simplifications: this is a code-point BPE over a supplied merge table/vocab, not
 *   HuggingFace tokenizers. No byte-level alphabet, ByteLevel pre-tokenizer,
 *   dropout, added/special tokens, normalization pipeline, suffix/prefix markers,
 *   or tokenizer.json pre/post processors; merges are taken literally from the
 *   request, not reconstructed from a trainer. "train" learns a standard
 *   frequency-maximizing BPE merge table, not tokenizers' BpeTrainer (no
 *   special_tokens, no initial_alphabet, no max_token_length, no character_coverage).
 *   Only the baseline request names and list[int] response shape are preserved;
 *   no claim of id equivalence to any external tokenizer is made.
 */
static inline int mulib_bpe_run(int input, int output)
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

        "MAX_VOCAB = 8192\n"

        "MAX_MERGES = 512\n"

        "MAX_WORDS = 2048\n"

        "MAX_CORPUS_CHARS = 131072\n"

        "\n"

        "def _bpe_parts(r):\n"

        "    m = _read_model(r)\n"

        "    inner = m.get(\"model\", m)\n"

        "    if not isinstance(inner, dict):\n"

        "        _fail(\"model.model must be an object\")\n"

        "    typ = inner.get(\"type\", \"BPE\")\n"

        "    if not isinstance(typ, str) or typ.lower() != \"bpe\":\n"

        "        _fail(\"model type is not BPE\")\n"

        "    vocab = inner.get(\"vocab\")\n"

        "    if not isinstance(vocab, dict):\n"

        "        _fail(\"model.vocab must be an object\")\n"

        "    if len(vocab) > MAX_VOCAB:\n"

        "        _fail(\"vocab exceeds cap\")\n"

        "    for k, v in vocab.items():\n"

        "        _str(k, \"vocab key\", 1, 128)\n"

        "        if isinstance(v, bool) or not isinstance(v, int) or not 0 <= v <= 2147483647:\n"

        "            _fail(\"vocab ids must be nonnegative integers\")\n"

        "    raw = inner.get(\"merges\", [])\n"

        "    _list(raw, \"model.merges\", 0, MAX_MERGES)\n"

        "    rank, merges = {}, []\n"

        "    for mrg in raw:\n"

        "        if isinstance(mrg, str):\n"

        "            parts = _str(mrg, \"merge\", 1, 256).split(\" \")\n"

        "            if len(parts) != 2 or not parts[0] or not parts[1]:\n"

        "                _fail(\"merge must be 'A B'\")\n"

        "            pair = (parts[0], parts[1])\n"

        "        elif isinstance(mrg, list) and len(mrg) == 2 and all(isinstance(x, str) for x in mrg):\n"

        "            pair = (mrg[0], mrg[1])\n"

        "            _str(pair[0], \"merge symbol\", 1, 128)\n"

        "            _str(pair[1], \"merge symbol\", 1, 128)\n"

        "        else:\n"

        "            _fail(\"merge must be a string or 2-string list\")\n"

        "        if pair in rank:\n"

        "            _fail(\"duplicate merge\")\n"

        "        rank[pair] = len(merges)\n"

        "        merges.append(pair[0] + \" \" + pair[1])\n"

        "    return vocab, rank, merges, inner\n"

        "\n"

        "def _apply(word, rank):\n"

        "    parts = list(word)\n"

        "    steps = 0\n"

        "    while len(parts) > 1:\n"

        "        best = None\n"

        "        for i in range(len(parts) - 1):\n"

        "            v = rank.get((parts[i], parts[i + 1]))\n"

        "            if v is not None and (best is None or v < best[0]):\n"

        "                best = (v, i)\n"

        "        if best is None:\n"

        "            break\n"

        "        i = best[1]\n"

        "        parts = parts[:i] + [parts[i] + parts[i + 1]] + parts[i + 2:]\n"

        "        steps += 1\n"

        "        if steps > MAX_TEXT:\n"

        "            _fail(\"merge step cap exceeded\")\n"

        "    return parts, steps\n"

        "\n"

        "def _train(r, tok, norm, low, max_merges, vocab_size):\n"

        "    corpus = _opt(r, \"corpus\")\n"

        "    if corpus is None:\n"

        "        _fail(\"corpus is required for train mode\")\n"

        "    if isinstance(corpus, str):\n"

        "        corpus = [corpus]\n"

        "    _list(corpus, \"corpus\", 1, 256)\n"

        "    chunks = []\n"

        "    for c in corpus:\n"

        "        chunks.append(_check_text(_str(c, \"corpus line\", 0, MAX_TEXT), \"corpus line\"))\n"

        "    text = \"\\n\".join(chunks)\n"

        "    if len(text) > MAX_CORPUS_CHARS:\n"

        "        _fail(\"corpus exceeds cap\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    words = _tokens(text, tok)\n"

        "    if len(words) > MAX_WORDS:\n"

        "        _fail(\"corpus exceeds word cap\")\n"

        "    seqs = [list(w) for w in words]\n";
    static char program_2[] =
        "    vocab = {c: i for i, c in enumerate(sorted({c for s in seqs for c in s}))}\n"

        "    if len(vocab) > MAX_VOCAB:\n"

        "        _fail(\"alphabet exceeds cap\")\n"

        "    merges = []\n"

        "    for step in range(max_merges):\n"

        "        if vocab_size is not None and len(vocab) >= vocab_size:\n"

        "            break\n"

        "        counts = Counter()\n"

        "        for s in seqs:\n"

        "            for a, b in zip(s, s[1:]):\n"

        "                counts[(a, b)] += 1\n"

        "        if not counts:\n"

        "            break\n"

        "        pair = min(counts, key=lambda p: (-counts[p], p))\n"

        "        a, b = pair\n"

        "        token = a + b\n"

        "        if token not in vocab:\n"

        "            if len(vocab) >= MAX_VOCAB:\n"

        "                break\n"

        "            vocab[token] = len(vocab)\n"

        "        merges.append(a + \" \" + b)\n"

        "        for idx, s in enumerate(seqs):\n"

        "            out, i = [], 0\n"

        "            while i < len(s):\n"

        "                if i + 1 < len(s) and s[i] == a and s[i + 1] == b:\n"

        "                    out.append(token)\n"

        "                    i += 2\n"

        "                else:\n"

        "                    out.append(s[i])\n"

        "                    i += 1\n"

        "            seqs[idx] = out\n"

        "    return {\"vocab\": vocab, \"merges\": merges, \"vocab_size\": len(vocab),\n"

        "            \"iterations\": len(merges), \"words\": len(words), \"pre_tokenizer\": tok,\n"

        "            \"normalize\": norm, \"lowercase\": low}\n"

        "\n"

        "def _run(r):\n"

        "    mode = _enum(_opt(r, \"mode\", \"ids\"), \"mode\", (\"ids\", \"tokens\", \"train\", \"detail\"))\n"

        "    norm = _norm_form(_opt(r, \"normalize\", \"none\"))\n"

        "    low = _bool(_opt(r, \"lowercase\", False), \"lowercase\")\n"

        "    tok = _enum(_opt(r, \"pre_tokenizer\", \"word\"), \"pre_tokenizer\",\n"

        "                (\"word\", \"whitespace\", \"characters\"))\n"

        "    max_merges = _int(_opt(r, \"max_merges\", MAX_MERGES), \"max_merges\", 1, MAX_MERGES)\n"

        "    if mode == \"train\":\n"

        "        vs = _opt(r, \"vocab_size\")\n"

        "        if vs is not None:\n"

        "            vs = _int(vs, \"vocab_size\", 1, MAX_VOCAB)\n"

        "        return _train(r, tok, norm, low, max_merges, vs)\n"

        "    vocab, rank, merges, inner = _bpe_parts(r)\n"

        "    text = _check_text(_str(r.get(\"text\"), \"text\", 0, MAX_TEXT), \"text\")\n"

        "    text = _apply_norm(text, norm)\n"

        "    if low:\n"

        "        text = text.lower()\n"

        "    words = _tokens(text, tok)\n"

        "    if len(words) > MAX_WORDS:\n"

        "        _fail(\"text exceeds word cap\")\n"

        "    unk = _opt(r, \"unk_token\", inner.get(\"unk_token\", \"<unk>\"))\n"

        "    _str(unk, \"unk_token\", 1, 128)\n"

        "    if unk not in vocab:\n"

        "        _fail(\"unk_token is not in vocab\")\n"

        "    unk_id = vocab[unk]\n"

        "    pieces, flat, steps = [], [], 0\n"

        "    for w in words:\n"

        "        p, n = _apply(w, rank)\n"

        "        pieces.append(p)\n"

        "        flat.extend(p)\n"

        "        steps += n\n"

        "    if len(flat) > MAX_WORDS * MAX_TEXT:\n"

        "        _fail(\"token cap exceeded\")\n"

        "    ids = [vocab.get(p, unk_id) for p in flat]\n"

        "    if mode == \"ids\":\n"

        "        return ids\n"

        "    if mode == \"tokens\":\n"

        "        return flat\n"

        "    return {\"ids\": ids, \"tokens\": flat, \"pieces\": pieces, \"words\": words,\n"

        "            \"merges_applied\": steps, \"merge_count\": len(merges),\n"

        "            \"vocab_size\": len(vocab), \"model_type\": \"BPE\", \"normalize\": norm,\n"

        "            \"pre_tokenizer\": tok, \"lowercase\": low, \"unk_token\": unk}\n"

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

        "    except Exception:\n";
    static char program_3[] =
        "        _write({\"error\": \"internal error\"})\n"

        "        return 2\n"

        "\n"

        "sys.exit(_main())\n";
    char program[10215 + 1];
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
